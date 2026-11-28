#include "AI/ShooterHostileController.h"

#include "AI/ShooterHostile.h"
#include "Combat/HealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "ShooterCharacter.h"
#include "ShooterPlayerState.h"

AShooterHostileController::AShooterHostileController()
{
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
	BrainComponent = StateTreeAI;
}

void AShooterHostileController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	// 初次 Possess 可能早于 BeginPlay。首次启动由 Pawn 完成，Monster 需先占用全局名额。
	if (InPawn->HasActorBegunPlay())
	{
		StartCombat();
	}
}

void AShooterHostileController::OnUnPossess()
{
	StopCombat();
	Super::OnUnPossess();
}

void AShooterHostileController::StartCombat()
{
	const AShooterHostile* Hostile = Cast<AShooterHostile>(GetPawn());
	if (HasAuthority() && Hostile && Hostile->IsAlive() && ShooterCombat::IsCombatActive(GetWorld()) &&
		!StateTreeAI->IsRunning())
	{
		StateTreeAI->StartLogic();
	}
}

void AShooterHostileController::StopCombat()
{
	if (StateTreeAI->IsRunning())
	{
		StateTreeAI->StopLogic(TEXT("Hostile combat stopped"));
	}

	ClearTarget();
	if (AShooterHostile* Hostile = Cast<AShooterHostile>(GetPawn()))
	{
		Hostile->GetCharacterMovement()->StopMovementImmediately();
	}
}

bool AShooterHostileController::IsLivingPlayerTarget(const AShooterCharacter* Target) const
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed() || Target->IsDead())
	{
		return false;
	}

	const APlayerController* Player = Cast<APlayerController>(Target->GetController());
	const AShooterPlayerState* TargetState = Player ? Player->GetPlayerState<AShooterPlayerState>() : nullptr;
	return IsValid(TargetState) && Player->GetPawn() == Target && TargetState->IsMatchParticipant() &&
		ShooterCombat::AreHostile(GetPawn(), Target);
}

bool AShooterHostileController::AcquireTarget()
{
	if (GetLivingTarget())
	{
		return true;
	}

	// Monster 只在丢失目标时重新查找，维持追击目标的稳定性。
	AShooterCharacter* Nearest = FindNearestLivingPlayer();
	if (Nearest)
	{
		CurrentTarget = Nearest;
		Nearest->OnDestroyed.AddUniqueDynamic(this, &AShooterHostileController::HandleTargetDestroyed);
		Nearest->GetHealthComponent()->OnDeath.AddUniqueDynamic(this, &AShooterHostileController::HandleTargetDeath);
	}
	return Nearest != nullptr;
}

AShooterCharacter* AShooterHostileController::FindNearestLivingPlayer() const
{
	const FVector Origin = GetPawn()->GetActorLocation();
	AShooterCharacter* Nearest = nullptr;
	double NearestDistanceSq = TNumericLimits<double>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Player = It->Get();
		AShooterCharacter* Candidate = Player ? Cast<AShooterCharacter>(Player->GetPawn()) : nullptr;
		if (IsLivingPlayerTarget(Candidate))
		{
			const double DistanceSq = FVector::DistSquared(Origin, Candidate->GetActorLocation());
			if (DistanceSq < NearestDistanceSq)
			{
				Nearest = Candidate;
				NearestDistanceSq = DistanceSq;
			}
		}
	}

	return Nearest;
}

AShooterCharacter* AShooterHostileController::GetLivingTarget()
{
	AShooterCharacter* Target = CurrentTarget.Get();
	if (IsLivingPlayerTarget(Target))
	{
		return Target;
	}

	ClearTarget();
	return nullptr;
}

void AShooterHostileController::UpdateChase(AShooterCharacter& Target)
{
	// MoveToActor 会观察目标移动。只有寻路结束或失败后才限频提交新请求。
	const double Now = GetWorld()->GetTimeSeconds();
	if (GetMoveStatus() == EPathFollowingStatus::Idle && Now >= NextMoveRequestTime)
	{
		NextMoveRequestTime = Now + FMath::FRandRange(0.8f, 1.2f);
		MoveToActor(&Target, 30.0f, true, true, false);
	}
}

void AShooterHostileController::UpdateRetreat(float MinimumDistance)
{
	// 每次重新找最近的玩家，避免另一名玩家从侧后方接近时仍根据旧目标撤离。
	const AShooterCharacter* Nearest = FindNearestLivingPlayer();
	const bool bPathIdle = GetMoveStatus() == EPathFollowingStatus::Idle;
	const APawn* Enemy = GetPawn();
	const FVector PlayerOffset = Nearest ? Enemy->GetActorLocation() - Nearest->GetActorLocation() : FVector::ZeroVector;
	// 保持距离按地面水平距离计算。
	const double Distance = PlayerOffset.Size2D();
	if (!Nearest || Distance >= MinimumDistance)
	{
		if (!bPathIdle)
		{
			StopMovement();
		}
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	// 路径进行中不重复提交，寻路尝试之间至少间隔一秒。
	if (!bPathIdle || Now < NextMoveRequestTime)
	{
		return;
	}
	NextMoveRequestTime = Now + 1.0;

	const FVector Origin = Enemy->GetNavAgentLocation();
	const FVector Away = PlayerOffset.GetSafeNormal2D(UE_SMALL_NUMBER, Enemy->GetActorForwardVector());
	// 多退一小段作为缓冲，同时限制单次撤离距离。
	const double RetreatDistance = FMath::Clamp(MinimumDistance - Distance + 150.0, 250.0, 700.0);
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const ANavigationData* NavData = Nav ? Nav->GetNavDataForProps(Enemy->GetNavAgentPropertiesRef(), Origin) : nullptr;
	if (!NavData)
	{
		return;
	}

	// 先试背离玩家的方向，再试左右两个方向，每次只尝试少量完整路径。
	for (const float Heading : {0.0f, -65.0f, 65.0f})
	{
		const FVector Candidate = Origin + Away.RotateAngleAxis(Heading, FVector::UpVector) * RetreatDistance;
		FNavLocation Projected;
		if (Nav->ProjectPointToNavigation(Candidate, Projected, FVector(100.0, 100.0, 150.0), NavData) &&
			FVector::DistSquared2D(Projected.Location, Nearest->GetActorLocation()) > FMath::Square(Distance + 75.0) &&
			MoveToLocation(Projected.Location, 40.0f, false, true, false, false, nullptr, false) ==
				EPathFollowingRequestResult::RequestSuccessful)
		{
			return;
		}
	}
}

void AShooterHostileController::ClearTarget()
{
	if (CurrentTarget.IsExplicitlyNull())
	{
		return;
	}

	if (AShooterCharacter* Target = CurrentTarget.Get())
	{
		Target->OnDestroyed.RemoveDynamic(this, &AShooterHostileController::HandleTargetDestroyed);
		Target->GetHealthComponent()->OnDeath.RemoveDynamic(this, &AShooterHostileController::HandleTargetDeath);
	}
	CurrentTarget.Reset();
	NextMoveRequestTime = 0.0;
	StopMovement();
}

void AShooterHostileController::HandleTargetDeath()
{
	ClearTarget();
}

void AShooterHostileController::HandleTargetDestroyed(AActor* DestroyedActor)
{
	ClearTarget();
}
