#pragma once

#include "StateTreeTaskBase.h"
#include "ShooterHostileStateTreeTask.generated.h"

UENUM()
enum class EShooterHostilePhase : uint8
{
	Acquire,
	Chase,
	Attack
};

USTRUCT()
struct FShooterHostilePhaseData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Parameter")
	EShooterHostilePhase Phase = EShooterHostilePhase::Acquire;
};

/** 每个状态执行一项职责，实际跳转由 StateTree 的完成转移定义。 */
USTRUCT(meta=(DisplayName="Shooter Hostile Phase", Category="Shooter"))
struct FShooterHostilePhaseTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FShooterHostilePhaseData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	EStateTreeRunStatus Update(FStateTreeExecutionContext& Context) const;
};
