#pragma once

#include "AIController.h"
#include "ShooterHostileController.generated.h"

class AShooterCharacter;
class UStateTreeAIComponent;

/** 服务端持有目标与寻路请求，由 StateTree 调用各阶段的行为。 */
UCLASS()
class NETWORKDEMO_API AShooterHostileController : public AAIController
{
	GENERATED_BODY()

public:
	AShooterHostileController();

	void StartCombat();
	void StopCombat();
	bool AcquireTarget();
	AShooterCharacter* GetLivingTarget();
	void UpdateChase(AShooterCharacter& Target);
	void UpdateRetreat(float MinimumDistance);

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

	TWeakObjectPtr<AShooterCharacter> CurrentTarget;
	double NextMoveRequestTime = 0.0;

	bool IsLivingPlayerTarget(const AShooterCharacter* Target) const;
	AShooterCharacter* FindNearestLivingPlayer() const;
	void ClearTarget();

	UFUNCTION()
	void HandleTargetDeath();

	UFUNCTION()
	void HandleTargetDestroyed(AActor* DestroyedActor);
};
