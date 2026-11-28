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

	/** 使用已完成落点检查的位置。普通召唤和压测共用这一入口。 */
	bool SpawnMonster(TSubclassOf<AShooterMonster> MonsterClass, const FVector& Location, const FRotator& Rotation);
	/** 预放置、生成和复用的 Monster 申请同一份存活名额。 */
	bool RegisterMonster(AShooterMonster& Monster);
	/** 正常死亡和直接销毁都可调用，同一实例只释放一次。 */
	void UnregisterMonster(AShooterMonster& Monster);
	int32 GetAvailableMonsterSlots() const;
	bool IsMonsterStressRun() const { return MonsterStressCount != INDEX_NONE; }

	/** Enemy 死亡可回收活体和尸体。对局结束时也清理池中的空闲实例。 */
	void ClearMonsters(bool bKeepPool = true);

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

	/** 空闲实例上限。设为零可关闭复用。 */
	UPROPERTY(EditDefaultsOnly, Category="Match|Monsters", meta=(ClampMin="0", ClampMax="100"))
	int32 MonsterPoolCapacity = 100;

	/** 按实际扣血量计算的回血比例，0.2 表示 20%。 */
	UPROPERTY(EditDefaultsOnly, Category="Match|Monsters", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LifeStealRate = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category="Match", meta=(ClampMin="0.0"))
	float ReturnToRoomDelay = 5.0f;

	virtual void InitGameState() override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual bool ReadyToStartMatch_Implementation() override;
	virtual void FailedToRestartPlayer(AController* NewPlayer) override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleMatchHasEnded() override;

private:
	friend class AShooterMonster;

	TMap<TWeakObjectPtr<AController>, FTimerHandle> RestartTimers;
	FTimerHandle ReturnToRoomTimer;
	bool bReturningToRoom = false;
	/** 服务端名额的唯一来源，弱引用不会延长 Monster 的生命周期。 */
	TSet<TWeakObjectPtr<AShooterMonster>> LivingMonsters;
	/** 空闲列表仅供当前战斗世界取用，Actor 的生命周期仍由世界管理。 */
	TArray<TWeakObjectPtr<AShooterMonster>> IdleMonsters;
	bool bClearingMonsters = false;
	int32 MonsterStressCount = INDEX_NONE;
	int32 MonsterStressPlayers = 2;
	int32 MonsterStressBatchesRemaining = 0;
	int32 MonsterStressRecycleCycles = 0;
	/** 生成、击杀和等待入池共用一个计时器，结束对局时一起取消。 */
	FTimerHandle MonsterStressTimer;

	void RestartAfterDelay(TWeakObjectPtr<AController> WeakPlayer);
	void PublishMonsterPopulation();
	bool TryRecycleMonster(AShooterMonster& Monster);
	int32 GetMonsterPoolCapacity() const;
	void ApplyMonsterLifeSteal(const FShooterDamageResult& Result) const;
	URoomSubsystem& GetRooms() const;
	void CheckRoomPopulation();
	void BeginMonsterStressFill();
	void SpawnMonsterStressBatch();
	void KillMonsterStressWave();
};
