// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameFramework/GameMode.h"
#include "ShooterGameMode.generated.h"

struct FShooterDamageResult;

/** 服务器端对局规则和玩家复活。 */
UCLASS(abstract)
class NETWORKDEMO_API AShooterGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AShooterGameMode();

	virtual void StartMatch() override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
		const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void Logout(AController* Exiting) override;

	/** 服务端监听玩家属性组件结算后的结果。 */
	UFUNCTION()
	void HandleDamageResolved(const FShooterDamageResult& Result);

	/** 排队复活或重试出生，每个控制器最多一个计时器。 */
	void QueuePlayerRestart(AController* Player, float Delay);

	/** 后续房间流程可在结算完毕后主动调用。 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Match")
	void RequestReturnToRoom();

protected:
	/** 开局时同步到 GameState，供各端 HUD 显示。 */
	UPROPERTY(EditDefaultsOnly, Category="Match", meta=(ClampMin="1", UIMin="1"))
	int32 KillGoal = 10;

	virtual void InitGameState() override;
	virtual bool ReadyToStartMatch_Implementation() override;
	virtual void FailedToRestartPlayer(AController* NewPlayer) override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleMatchHasEnded() override;

	/** 结算后的服务端扩展点，由房间流程接管。 */
	UFUNCTION(BlueprintImplementableEvent, Category="Match", meta=(DisplayName="On Return To Room Requested"))
	void BP_OnReturnToRoomRequested();

private:
	static constexpr int32 MinPlayers = 2;
	static constexpr int32 MaxPlayers = 10;
	TMap<TWeakObjectPtr<AController>, FTimerHandle> RestartTimers;

	void RestartAfterDelay(TWeakObjectPtr<AController> WeakPlayer);
};
