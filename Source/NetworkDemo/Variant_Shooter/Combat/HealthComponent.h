#pragma once

#include "Components/ActorComponent.h"
#include "Combat/ShooterCombat.h"
#include "HealthComponent.generated.h"

USTRUCT()
struct FShooterHealthState
{
	GENERATED_BODY()

	UPROPERTY()
	float Maximum = 100.0f;

	UPROPERTY()
	float Current = 100.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FShooterHealthChanged, float, PreviousHealth, float, CurrentHealth);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FShooterDeath);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FShooterDamageResolved, const FShooterDamageResult&, Result);

UCLASS(ClassGroup=(Shooter), meta=(BlueprintSpawnableComponent))
class NETWORKDEMO_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHealthComponent();
	/** 开启同一个 Pawn 的下一次生命，并清除上一轮伤害归因。 */
	void ResetForRespawn();

	/** 该角色生成时的满血值，可在角色蓝图的组件面板设置。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Health", meta=(ClampMin="1.0"))
	float DefaultMaxHealth = 100.0f;

	UFUNCTION(BlueprintPure, Category="Health")
	float GetCurrentHealth() const { return HealthState.Current; }

	UFUNCTION(BlueprintPure, Category="Health")
	float GetMaxHealth() const { return HealthState.Maximum; }

	UFUNCTION(BlueprintPure, Category="Health")
	float GetHealthPercent() const { return HealthState.Current / HealthState.Maximum; }

	UFUNCTION(BlueprintPure, Category="Health")
	bool IsDead() const { return HealthState.Current <= 0.0f; }

	/** 返回实际回复量。已经死亡的 Pawn 由角色重生流程处理。 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Health")
	float Heal(float Amount);

	UFUNCTION(BlueprintPure, Category="Health")
	FShooterDamageResult GetLastDamageResult() const { return LastDamageResult; }

	/** 当前或最大生命值变化时，在服务器和对应客户端广播。 */
	UPROPERTY(BlueprintAssignable, Category="Health")
	FShooterHealthChanged OnHealthChanged;

	/** 首次观察到存活转为死亡时广播。 */
	UPROPERTY(BlueprintAssignable, Category="Health")
	FShooterDeath OnDeath;

	/** 仅服务器广播，提供本次实际伤害和击杀归因。 */
	UPROPERTY(BlueprintAssignable, Category="Health")
	FShooterDamageResolved OnDamageResolved;

protected:
	virtual void InitializeComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	friend FShooterDamageResult ShooterCombat::ApplyDamage(UHealthComponent&, float, AController*, AActor*);

	/** 由公共战斗入口校验敌对关系后调用。 */
	FShooterDamageResult ApplyDamage(float Amount, const FShooterDamageSource& Source);

	UPROPERTY(ReplicatedUsing=OnRep_HealthState)
	FShooterHealthState HealthState;

	UPROPERTY(Transient)
	FShooterDamageResult LastDamageResult;

	/** 防止同步委托在本次结算结束前递归修改同一个组件。 */
	bool bProcessingHealthChange = false;

	UFUNCTION()
	void OnRep_HealthState(FShooterHealthState PreviousState);
};
