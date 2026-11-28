#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "ShooterCombat.generated.h"

class AActor;
class AController;
class APlayerState;
class UHealthComponent;
class UWorld;

UENUM(BlueprintType)
enum class EShooterCombatRole : uint8
{
	None UMETA(Hidden),
	Player,
	Enemy,
	Monster
};

UINTERFACE()
class NETWORKDEMO_API UShooterCombatant : public UInterface
{
	GENERATED_BODY()
};

class NETWORKDEMO_API IShooterCombatant
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Combat")
	EShooterCombatRole GetCombatRole() const;
};

/** 发射时抓取来源，射手换 Pawn 后仍可用 Controller 或 PlayerState 归因。 */
USTRUCT(BlueprintType)
struct FShooterDamageSource
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	EShooterCombatRole Role = EShooterCombatRole::None;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	TWeakObjectPtr<AActor> Attacker;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	TWeakObjectPtr<AController> Controller;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	TWeakObjectPtr<APlayerState> PlayerState;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	TWeakObjectPtr<AActor> DamageCauser;
};

/** 一次有效伤害的结算结果，供服务器端的后续玩法读取。 */
USTRUCT(BlueprintType)
struct FShooterDamageResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	float HealthBefore = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	float HealthAfter = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	float AppliedDamage = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	bool bKilled = false;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	TWeakObjectPtr<AActor> Victim;

	UPROPERTY(BlueprintReadOnly, Category="Combat")
	FShooterDamageSource Source;
};

namespace ShooterCombat
{
	EShooterCombatRole GetRole(const AActor* Actor);
	FShooterDamageSource CaptureSource(AActor* Attacker, AController* Controller, AActor* DamageCauser);
	bool AreHostile(AActor* Attacker, const AActor* Target);

	/** 仅在服务器的对局进行阶段开放战斗入口。 */
	bool IsCombatActive(const UWorld* World);

	/** UE 的 TakeDamage 入口统一从这里校验敌对关系，再交给组件结算。 */
	FShooterDamageResult ApplyDamage(UHealthComponent& Health, float Amount, AController* Instigator, AActor* Causer);
}
