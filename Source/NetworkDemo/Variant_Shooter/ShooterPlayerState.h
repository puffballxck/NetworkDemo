#pragma once

#include "GameFramework/PlayerState.h"
#include "ShooterPlayerState.generated.h"

/** 个人战绩跟随 PlayerState，换 Pawn 时继续保留。 */
UCLASS()
class NETWORKDEMO_API AShooterPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Match")
	int32 GetKillCount() const { return KillCount; }

	UFUNCTION(BlueprintPure, Category="Match")
	int32 GetDeathCount() const { return DeathCount; }

	/** 计分和名单共用的真人参与者判断。 */
	bool IsMatchParticipant() const;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnRep_PlayerName() override;
	virtual void OnRep_PlayerId() override;

private:
	friend class AShooterGameMode;

	void RecordKill();
	void RecordDeath();

	UPROPERTY(ReplicatedUsing=OnRep_MatchStats)
	int32 KillCount = 0;

	UPROPERTY(ReplicatedUsing=OnRep_MatchStats)
	int32 DeathCount = 0;

	/** 服务器结算和客户端收到复制都走同一个计分板通知。 */
	UFUNCTION()
	void OnRep_MatchStats();
};
