#pragma once

#include "Combat/ShooterCombat.h"
#include "GameFramework/Character.h"
#include "ShooterHostile.generated.h"

class AShooterCharacter;
class UAnimMontage;
class UStaticMeshComponent;
class UShooterSummonComponent;

/** Enemy 和 Monster 的复制、受伤和死亡共用入口。 */
UCLASS(Abstract)
class NETWORKDEMO_API AShooterHostile : public ACharacter, public IShooterCombatant
{
	GENERATED_BODY()

public:
	AShooterHostile();

	void StartMatchAI();
	virtual void StopMatchAI();
	bool IsAlive() const;
	bool IsInAttackRange(const AShooterCharacter& Target) const;
	void TryAttack(AShooterCharacter& Target);

	virtual float TakeDamage(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator,
		AActor* DamageCauser) override;

protected:
	virtual void PostInitializeComponents() override;
	virtual void HandleServerDeath();
	virtual USceneComponent* GetPresentationMesh() const;
	virtual bool CanAttackPlayers() const { return true; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<UHealthComponent> HealthComponent;

	/** 攻击距离以双方胶囊的中心计算，单位为厘米。 */
	UPROPERTY(EditDefaultsOnly, Category="Combat", meta=(ClampMin="1.0", Units="cm"))
	float AttackRange = 145.0f;

	UPROPERTY(EditDefaultsOnly, Category="Combat", meta=(ClampMin="0.1", Units="s"))
	float AttackInterval = 1.0f;

	UPROPERTY(EditDefaultsOnly, Category="Combat", meta=(ClampMin="1.0"))
	float AttackDamage = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category="Presentation")
	TObjectPtr<UAnimMontage> AttackMontage;

	UPROPERTY(EditDefaultsOnly, Category="Presentation")
	TObjectPtr<UAnimMontage> DeathMontage;

	/** 仅在有画面的实例播放，可为静态网格接 Timeline、音效或特效。 */
	UFUNCTION(BlueprintImplementableEvent, Category="Presentation", meta=(DisplayName="On Hostile Attack"))
	void BP_OnHostileAttack();

	/** 服务端复制的血量归零后，由各有画面的实例播放。 */
	UFUNCTION(BlueprintImplementableEvent, Category="Presentation", meta=(DisplayName="On Hostile Death"))
	void BP_OnHostileDeath();

private:
	double NextAttackTime = 0.0;
	FTimerHandle AttackPoseTimer;
	FVector RestingMeshScale = FVector::OneVector;

	void ResetAttackPose();

	UFUNCTION()
	void HandleDeath();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayAttack();
};

/** 死亡后沿用当前蓝图类，在最初布置点附近的 NavMesh 上随机重生。 */
UCLASS()
class NETWORKDEMO_API AShooterEnemy : public AShooterHostile
{
	GENERATED_BODY()

public:
	AShooterEnemy();
	virtual EShooterCombatRole GetCombatRole_Implementation() const override { return EShooterCombatRole::Enemy; }
	virtual void StopMatchAI() override;
	UShooterSummonComponent* GetSummonComponent() const { return SummonComponent; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void HandleServerDeath() override;
	virtual bool CanAttackPlayers() const override { return false; }

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UShooterSummonComponent> SummonComponent;

	UPROPERTY(EditDefaultsOnly, Category="Respawn", meta=(ClampMin="0.1", Units="s"))
	float RespawnDelay = 5.0f;

	UPROPERTY(EditInstanceOnly, Category="Respawn", meta=(ClampMin="100.0", Units="cm"))
	float RespawnRadius = 1500.0f;

	TOptional<FVector> SpawnOrigin;
	FTimerHandle RespawnTimer;

	void Respawn();
};

/** 用独立的静态网格组件展示，可在蓝图中换成任意简单网格。 */
UCLASS()
class NETWORKDEMO_API AShooterMonster : public AShooterHostile
{
	GENERATED_BODY()

public:
	AShooterMonster();
	virtual EShooterCombatRole GetCombatRole_Implementation() const override { return EShooterCombatRole::Monster; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void HandleServerDeath() override;
	virtual USceneComponent* GetPresentationMesh() const override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStaticMeshComponent> MonsterMesh;
};
