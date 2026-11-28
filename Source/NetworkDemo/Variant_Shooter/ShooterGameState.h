#pragma once

#include "GameFramework/GameState.h"
#include "ShooterGameState.generated.h"

class AShooterPlayerState;

/** 给 UMG 使用的阶段，直接从原生 MatchState 映射。 */
UENUM(BlueprintType)
enum class EShooterMatchPhase : uint8
{
	WaitingToStart,
	InProgress,
	Finished
};

USTRUCT()
struct FShooterMatchResult
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AShooterPlayerState> Winner;

	/** 与获胜者名称一同复制，客户端可在 Actor 引用解析前比较身份。 */
	UPROPERTY()
	int32 WinnerPlayerId = INDEX_NONE;

	/** 保存结算时的名字，获胜者离开后仍可显示。 */
	UPROPERTY()
	FString WinnerName;
};

DECLARE_MULTICAST_DELEGATE(FShooterMatchDataChanged);

/** 复制胜利目标和结算结果，沿用 UE 的 MatchState 与 PlayerArray。 */
UCLASS()
class NETWORKDEMO_API AShooterGameState : public AGameState
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Match")
	EShooterMatchPhase GetMatchPhase() const;

	UFUNCTION(BlueprintPure, Category="Match")
	int32 GetKillGoal() const { return KillGoal; }

	UFUNCTION(BlueprintPure, Category="Match")
	AShooterPlayerState* GetWinner() const { return MatchResult.Winner; }

	int32 GetWinnerPlayerId() const { return MatchResult.WinnerPlayerId; }

	UFUNCTION(BlueprintPure, Category="Match")
	FString GetWinnerName() const { return MatchResult.WinnerName; }

	/** 有阶段、名单、战绩或结算数据变化时通知本地 HUD。 */
	FShooterMatchDataChanged OnMatchDataChanged;

	/** 沿用原生名单的增删，只在名单实际变化时通知界面。 */
	virtual void AddPlayerState(APlayerState* PlayerState) override;
	virtual void RemovePlayerState(APlayerState* PlayerState) override;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnRep_MatchState() override;

private:
	friend class AShooterGameMode;

	void SetKillGoal(int32 NewKillGoal);
	void SetWinner(AShooterPlayerState* Winner);

	UPROPERTY(ReplicatedUsing=OnRep_MatchData)
	int32 KillGoal = 10;

	UPROPERTY(ReplicatedUsing=OnRep_MatchData)
	FShooterMatchResult MatchResult;

	UFUNCTION()
	void OnRep_MatchData();
};
