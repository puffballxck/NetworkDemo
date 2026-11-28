#include "AI/ShooterHostileStateTreeTask.h"

#include "AI/ShooterHostile.h"
#include "AI/ShooterHostileController.h"
#include "AI/ShooterSummonComponent.h"
#include "ShooterCharacter.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FShooterHostilePhaseTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	return Update(Context);
}

EStateTreeRunStatus FShooterHostilePhaseTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	return Update(Context);
}

EStateTreeRunStatus FShooterHostilePhaseTask::Update(FStateTreeExecutionContext& Context) const
{
	UObject* Owner = Context.GetOwner();
	AShooterHostileController* AI = Cast<AShooterHostileController>(Owner);
	AShooterHostile* Hostile = AI ? Cast<AShooterHostile>(AI->GetPawn()) : nullptr;
	if (!Hostile || !Hostile->IsAlive() || !ShooterCombat::IsCombatActive(Hostile->GetWorld()))
	{
		return EStateTreeRunStatus::Stopped;
	}

	const EShooterHostilePhase Phase = Context.GetInstanceData(*this).Phase;
	if (Phase == EShooterHostilePhase::Acquire)
	{
		return AI->AcquireTarget() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
	}

	AShooterCharacter* Target = AI->GetLivingTarget();
	if (!Target)
	{
		return EStateTreeRunStatus::Failed;
	}

	const bool bInRange = Hostile->IsInAttackRange(*Target);
	if (Phase == EShooterHostilePhase::Chase)
	{
		if (bInRange)
		{
			return EStateTreeRunStatus::Succeeded;
		}
		AI->UpdateChase(*Target);
	}
	else
	{
		if (!bInRange)
		{
			return EStateTreeRunStatus::Succeeded;
		}
		Hostile->TryAttack(*Target);
	}

	return EStateTreeRunStatus::Running;
}

void FShooterHostilePhaseTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	if (Context.GetInstanceData(*this).Phase == EShooterHostilePhase::Chase)
	{
		// 进攻击状态或丢失目标时终止旧路径；玩家移动后再由 Chase 重新请求。
		UObject* Owner = Context.GetOwner();
		if (AShooterHostileController* AI = Cast<AShooterHostileController>(Owner))
		{
			AI->StopMovement();
		}
	}
}

FShooterEnemySummonTask::FShooterEnemySummonTask()
{
	// 随当前状态更新，召唤任务不会自行要求每帧运行。
	bConsideredForScheduling = false;
#if WITH_EDITORONLY_DATA
	// 召唤作为后台任务运行，其结果不参与 StateTree 的完成判定。
	bConsideredForCompletion = false;
#endif
}

EStateTreeRunStatus FShooterEnemySummonTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	UObject* Owner = Context.GetOwner();
	const AShooterHostileController* AI = Cast<AShooterHostileController>(Owner);
	const AShooterEnemy* Enemy = AI ? Cast<AShooterEnemy>(AI->GetPawn()) : nullptr;
	Context.GetInstanceData(*this).Summon = Enemy ? Enemy->GetSummonComponent() : nullptr;
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FShooterEnemySummonTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	if (UShooterSummonComponent* Summon = Context.GetInstanceData(*this).Summon.Get())
	{
		// Task 只转发更新，冷却与服务端权限由组件统一校验。
		Summon->TrySummon();
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FShooterEnemyKeepDistanceTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	UObject* Owner = Context.GetOwner();
	AShooterHostileController* AI = Cast<AShooterHostileController>(Owner);
	const AShooterEnemy* Enemy = AI ? Cast<AShooterEnemy>(AI->GetPawn()) : nullptr;
	if (!Enemy || !Enemy->IsAlive() || !ShooterCombat::IsCombatActive(Enemy->GetWorld()))
	{
		return EStateTreeRunStatus::Stopped;
	}

	AI->UpdateRetreat(Context.GetInstanceData(*this).MinimumDistance);
	return EStateTreeRunStatus::Running;
}
