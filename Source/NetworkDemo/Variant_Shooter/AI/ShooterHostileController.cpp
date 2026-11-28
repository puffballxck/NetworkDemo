#include "AI/ShooterHostileController.h"

#include "AI/ShooterHostile.h"
#include "Combat/HealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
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
		bStaggerMonsterUpdates = Hostile->IsA<AShooterMonster>() && AShooterMonster::UsesOptimizedRuntime();
		bUseMonsterBlockBackoff = bStaggerMonsterUpdates;
#if !UE_BUILD_SHIPPING
		// 对照时只恢复原生受阻策略，继续使用 Phase 7 的 StateTree 与复制参数。
		static const bool bUseBlockBaseline = FParse::Param(FCommandLine::Get(), TEXT("MonsterBlockBaseline"));
		bUseMonsterBlockBackoff &= !bUseBlockBaseline;
#endif
		if (bUseMonsterBlockBackoff)
		{
			// 保留原生的 10 cm 判定距离，用更短的位置采样窗口识别长时间互堵。
			GetPathFollowingComponent()->SetBlockDetection(10.0f, 0.2f, 4);
		}
		if (bStaggerMonsterUpdates)
		{
			// 同一波生成的 Monster 分开申请首条路径，避免集中调用同步寻路。
			NextMoveRequestTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(0.03f, 0.20f);
		}
		StateTreeAI->StartLogic();
	}
}

void AShooterHostileController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	if (bUseMonsterBlockBackoff && Result.Code == EPathFollowingResult::Blocked)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterBlockedRetry);
		// 原生 PathFollowing 已停止移动。保留现有限频，并把下一次请求错开。
		NextMoveRequestTime = FMath::Max(NextMoveRequestTime,
			GetWorld()->GetTimeSeconds() + FMath::FRandRange(0.25f, 0.5f));
	}
	Super::OnMoveCompleted(RequestID, Result);
}

void AShooterHostileController::StopCombat()
{
	if (StateTreeAI->IsRunning())
	{
		StateTreeAI->StopLogic(TEXT("Hostile combat stopped"));
	}

	ClearTarget();
	if (GetMoveStatus() != EPathFollowingStatus::Idle)
	{
		StopMovement();
	}
	// Controller 可能被下一次生命复用，上一轮的追击限频和目标搜索冷却在停机时清零。
	NextMoveRequestTime = 0.0;
	NextTargetSearchTime = 0.0;
	if (AShooterHostile* Hostile = Cast<AShooterHostile>(GetPawn()))
	{
		Hostile->GetCharacterMovement()->StopMovementImmediately();
	}
}

void AShooterHostileController::SetPoolInactive(bool bInactive)
{
	UPathFollowingComponent* PathFollowing = GetPathFollowingComponent();
	if (bInactive)
	{
		StopCombat();
		// 寻路组件有独立的 Tick，分别保存并恢复两个 Tick 的启用状态。
		bActiveControllerTick = IsActorTickEnabled();
		bActivePathTick = PathFollowing->IsComponentTickEnabled();
	}
	SetActorTickEnabled(!bInactive && bActiveControllerTick);
	PathFollowing->SetComponentTickEnabled(!bInactive && bActivePathTick);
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
	if (bStaggerMonsterUpdates)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now < NextTargetSearchTime)
		{
			return false;
		}
		NextTargetSearchTime = Now + FMath::FRandRange(0.16f, 0.28f);
	}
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
