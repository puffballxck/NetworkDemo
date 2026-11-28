#pragma once

#include "StateTreeTaskBase.h"
#include "StateTreeExecutionTypes.h"
#include "ShooterHostileStateTreeTask.generated.h"

class UShooterSummonComponent;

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
	UE::StateTree::FScheduledTickHandle TickRequest;
};

/** 每个状态执行一项职责，实际跳转由 StateTree 的完成转移定义。 */
USTRUCT(meta=(DisplayName="Shooter Hostile Phase", Category="Shooter"))
struct FShooterHostilePhaseTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FShooterHostilePhaseData;
	FShooterHostilePhaseTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	EStateTreeRunStatus Update(FStateTreeExecutionContext& Context) const;
};

USTRUCT()
struct FShooterEnemySummonData
{
	GENERATED_BODY()

	/** 每次树启动时记录组件，后续更新直接访问。 */
	UPROPERTY(Transient)
	TWeakObjectPtr<UShooterSummonComponent> Summon;
};

/** Enemy 树的全局任务，使用状态更新驱动 SummonComponent 的冷却判断。 */
USTRUCT(meta=(DisplayName="Shooter Summon Monsters", Category="Shooter"))
struct FShooterEnemySummonTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FShooterEnemySummonData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	FShooterEnemySummonTask();
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};

USTRUCT()
struct FShooterEnemyKeepDistanceData
{
	GENERATED_BODY()

	/** 玩家进入这个水平距离后，Enemy 才尝试后退。 */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="1.0", Units="cm"))
	float MinimumDistance = 850.0f;
};

/** Enemy 被逼近时寻找撤离位置，距离足够时原地等待下一波召唤。 */
USTRUCT(meta=(DisplayName="Shooter Keep Player Distance", Category="Shooter"))
struct FShooterEnemyKeepDistanceTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FShooterEnemyKeepDistanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};
