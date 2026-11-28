// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameFramework/GameMode.h"
#include "ShooterGameMode.generated.h"

struct FShooterDamageResult;
class AShooterMonster;
class URoomSubsystem;

/** 服务器端对局规则和玩家复活。 */
UCLASS(abstract)
class NETWORKDEMO_API AShooterGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AShooterGameMode();

	virtual void StartMatch() override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
		const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void Logout(AController* Exiting) override;
	virtual void PostSeamlessTravel() override;

	/** 服务端监听玩家与 Monster 的伤害结果，处理真人计分和吸血。 */
	UFUNCTION()
	void HandleDamageResolved(const FShooterDamageResult& Result);

	/** 预放置与运行时生成的 Monster 都在 BeginPlay 申请同一份名额。 */
	bool RegisterMonster(AShooterMonster& Monster);
	/** 正常死亡和直接销毁都可调用，同一实例只释放一次。 */
	void UnregisterMonster(AShooterMonster& Monster);
	int32 GetAvailableMonsterSlots() const;

	/** Enemy 死亡和对局结束共用，包含仍有死亡表现的 Monster。 */
	void ClearMonsters();

	/** 排队复活或重试出生，每个控制器最多一个计时器。 */
	void QueuePlayerRestart(AController* Player, float Delay);

	/** 服务端结束本轮后带所有仍在线的玩家返回房间。 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Match")
	void RequestReturnToRoom();

protected:
	/** 开局时同步到 GameState，供各端 HUD 显示。 */
	UPROPERTY(EditDefaultsOnly, Category="Match", meta=(ClampMin="1", UIMin="1"))
	int32 KillGoal = 10;

	/** 全场只统计存活的 Monster，设为零可关闭该对局的 Monster。 */
	UPROPERTY(EditDefaultsOnly, Category="Match|Monsters", meta=(ClampMin="0"))
	int32 MonsterLimit = 100;

	/** 按实际扣血量计算的回血比例，0.2 表示 20%。 */
	UPROPERTY(EditDefaultsOnly, Category="Match|Monsters", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LifeStealRate = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category="Match", meta=(ClampMin="0.0"))
	float ReturnToRoomDelay = 5.0f;

	virtual void InitGameState() override;
	virtual bool ReadyToStartMatch_Implementation() override;
	virtual void FailedToRestartPlayer(AController* NewPlayer) override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleMatchHasEnded() override;

private:
	TMap<TWeakObjectPtr<AController>, FTimerHandle> RestartTimers;
	FTimerHandle ReturnToRoomTimer;
	bool bReturningToRoom = false;
	/** 服务端名额的唯一来源，弱引用不会延长 Monster 的生命周期。 */
	TSet<TWeakObjectPtr<AShooterMonster>> LivingMonsters;
	bool bClearingMonsters = false;

	void RestartAfterDelay(TWeakObjectPtr<AController> WeakPlayer);
	void PublishMonsterPopulation();
	void ApplyMonsterLifeSteal(const FShooterDamageResult& Result) const;
	URoomSubsystem& GetRooms() const;
	void CheckRoomPopulation();
};
