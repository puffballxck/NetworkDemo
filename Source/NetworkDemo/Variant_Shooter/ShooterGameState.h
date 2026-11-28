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

/** 同一属性承载数量和上限，客户端始终用成对的数据刷新 HUD。 */
USTRUCT()
struct FShooterMonsterPopulation
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Count = 0;

	UPROPERTY()
	int32 Limit = 100;
};

/** 复制胜利目标、结算结果和 Monster 数量。 */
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

	UFUNCTION(BlueprintPure, Category="Match|Monsters")
	int32 GetMonsterCount() const { return MonsterPopulation.Count; }

	UFUNCTION(BlueprintPure, Category="Match|Monsters")
	int32 GetMonsterLimit() const { return MonsterPopulation.Limit; }

	/** 有阶段、名单、战绩或结算数据变化时通知本地 HUD。 */
	FShooterMatchDataChanged OnMatchDataChanged;

	/** 数量变化单独通知战斗 HUD，避免刷计分板和结算界面。 */
	FShooterMatchDataChanged OnMonsterPopulationChanged;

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
	void SetMonsterPopulation(int32 Count, int32 Limit);

	UPROPERTY(ReplicatedUsing=OnRep_MatchData)
	int32 KillGoal = 10;

	UPROPERTY(ReplicatedUsing=OnRep_MatchData)
	FShooterMatchResult MatchResult;

	UPROPERTY(ReplicatedUsing=OnRep_MonsterPopulation)
	FShooterMonsterPopulation MonsterPopulation;

	UFUNCTION()
	void OnRep_MatchData();

	UFUNCTION()
	void OnRep_MonsterPopulation();
};
