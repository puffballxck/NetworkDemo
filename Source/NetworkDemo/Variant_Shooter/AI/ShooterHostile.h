#pragma once

#include "Combat/ShooterCombat.h"
#include "GameFramework/Character.h"
#include "ShooterHostile.generated.h"

class AShooterCharacter;
class AShooterGameMode;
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
	virtual bool IsAlive() const;
	bool IsInAttackRange(const AShooterCharacter& Target) const;
	void TryAttack(AShooterCharacter& Target);

	virtual float TakeDamage(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator,
		AActor* DamageCauser) override;

protected:
	virtual void PostInitializeComponents() override;
	virtual void HandleServerDeath();
	virtual bool RetainControllerOnDeath() const { return false; }
	virtual uint32 GetAttackPresentationLife() const { return 0; }
	virtual USceneComponent* GetPresentationMesh() const;
	virtual bool CanAttackPlayers() const { return true; }
	void ApplyDeathPresentation();
	void ResetForNextLife();

	UFUNCTION()
	virtual void HandleDeath();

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

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayAttack(uint32 AttackLife);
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

UENUM()
enum class EShooterMonsterLifePhase : uint8
{
	/** 占用存活名额，可以移动和参与战斗。 */
	Active,
	/** 已释放存活名额，等待死亡表现结束。 */
	Dying,
	/** 已停用碰撞和 AI，等待战斗 GameMode 取用。 */
	Pooled
};

USTRUCT()
struct FShooterMonsterLife
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 Generation = 0;

	UPROPERTY()
	EShooterMonsterLifePhase Phase = EShooterMonsterLifePhase::Active;
};

/** 用独立的静态网格组件展示，可在蓝图中换成任意简单网格。 */
UCLASS()
class NETWORKDEMO_API AShooterMonster : public AShooterHostile
{
	GENERATED_BODY()

public:
	AShooterMonster();
	/** 开发版压测可回到 Phase 6 的 Monster 更新策略做对照。 */
	static bool UsesOptimizedRuntime();
	virtual bool IsAlive() const override;
	virtual EShooterCombatRole GetCombatRole_Implementation() const override { return EShooterCombatRole::Monster; }

protected:
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void LifeSpanExpired() override;
	virtual void HandleDeath() override;
	virtual void HandleServerDeath() override;
	virtual bool RetainControllerOnDeath() const override { return bPoolManaged; }
	virtual uint32 GetAttackPresentationLife() const override { return MonsterLife.Generation; }
	virtual USceneComponent* GetPresentationMesh() const override;

	/** 每次池内复用时可重置蓝图自定义的死亡 Timeline 或特效。 */
	UFUNCTION(BlueprintImplementableEvent, Category="Presentation", meta=(DisplayName="On Monster Reactivated"))
	void BP_OnMonsterReactivated();

private:
	friend class AShooterGameMode;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStaticMeshComponent> MonsterMesh;

	/** 阶段和代次一起复制。只收到重用后的 Active 也能重置上次的表现。 */
	UPROPERTY(ReplicatedUsing=OnRep_MonsterLife)
	FShooterMonsterLife MonsterLife;
	/** 由 GameMode 在生成运行时实例时标记。地图实例可以有独立配置。 */
	bool bPoolManaged = false;
	/** 记录各实例的初始组件配置，重新激活时恢复对应蓝图的值。 */
	bool bActiveActorTick = false;
	bool bActiveMovementTick = false;
	bool bActiveDamageable = false;
	bool bMeshHiddenByDefault = false;
	bool bMonsterMeshHiddenByDefault = false;
	TEnumAsByte<ECollisionEnabled::Type> ActiveCapsuleCollision = ECollisionEnabled::QueryAndPhysics;

	bool ReactivateFromPool(const FVector& Location, const FRotator& Rotation, AShooterGameMode& GameMode);
	void DeactivateToPool();
	void EnterPoolPresentation();
	void RestoreActivePresentation();
	bool RegisterActiveLife(AShooterGameMode& GameMode);

	UFUNCTION()
	void OnRep_MonsterLife(FShooterMonsterLife PreviousLife);
};
