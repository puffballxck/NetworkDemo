#include "AI/ShooterHostileController.h"

#include "AI/ShooterHostile.h"
#include "Combat/HealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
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
	StartCombat();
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

	// 只在没有有效目标时扫描玩家控制器；不轮询世界里的 Pawn，也不反复抢目标。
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

	if (Nearest)
	{
		CurrentTarget = Nearest;
		Nearest->OnDestroyed.AddUniqueDynamic(this, &AShooterHostileController::HandleTargetDestroyed);
		Nearest->GetHealthComponent()->OnDeath.AddUniqueDynamic(this, &AShooterHostileController::HandleTargetDeath);
	}
	return Nearest != nullptr;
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
