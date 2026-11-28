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
	/** 保留控制器与 Pawn 的 Possess 关系，在池中暂停控制器和寻路 Tick。 */
	void SetPoolInactive(bool bInactive);
	bool AcquireTarget();
	AShooterCharacter* GetLivingTarget();
	void UpdateChase(AShooterCharacter& Target);
	void UpdateRetreat(float MinimumDistance);

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

	TWeakObjectPtr<AShooterCharacter> CurrentTarget;
	double NextMoveRequestTime = 0.0;
	double NextTargetSearchTime = 0.0;
	bool bStaggerMonsterUpdates = false;
	bool bUseMonsterBlockBackoff = false;
	bool bActiveControllerTick = false;
	bool bActivePathTick = false;

	bool IsLivingPlayerTarget(const AShooterCharacter* Target) const;
	AShooterCharacter* FindNearestLivingPlayer() const;
	void ClearTarget();

	UFUNCTION()
	void HandleTargetDeath();

	UFUNCTION()
	void HandleTargetDestroyed(AActor* DestroyedActor);
};
