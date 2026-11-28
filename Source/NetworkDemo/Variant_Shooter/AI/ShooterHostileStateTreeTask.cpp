#include "AI/ShooterHostileStateTreeTask.h"

#include "AI/ShooterHostile.h"
#include "AI/ShooterHostileController.h"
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
