#include "ShooterGameState.h"
#include "Net/UnrealNetwork.h"
#include "ShooterPlayerState.h"

EShooterMatchPhase AShooterGameState::GetMatchPhase() const
{
	if (IsMatchInProgress())
	{
		return EShooterMatchPhase::InProgress;
	}

	return HasMatchEnded() ? EShooterMatchPhase::Finished : EShooterMatchPhase::WaitingToStart;
}

void AShooterGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AShooterGameState, KillGoal);
	DOREPLIFETIME(AShooterGameState, MatchResult);
}

void AShooterGameState::AddPlayerState(APlayerState* PlayerState)
{
	const int32 PreviousNum = PlayerArray.Num();
	Super::AddPlayerState(PlayerState);
	if (PlayerArray.Num() != PreviousNum)
	{
		OnMatchDataChanged.Broadcast();
	}
}

void AShooterGameState::RemovePlayerState(APlayerState* PlayerState)
{
	const int32 PreviousNum = PlayerArray.Num();
	Super::RemovePlayerState(PlayerState);
	if (PlayerArray.Num() != PreviousNum)
	{
		OnMatchDataChanged.Broadcast();
	}
}

void AShooterGameState::SetKillGoal(int32 NewKillGoal)
{
	check(HasAuthority());
	KillGoal = FMath::Max(1, NewKillGoal);
	OnRep_MatchData();
}

void AShooterGameState::SetWinner(AShooterPlayerState* Winner)
{
	check(HasAuthority());
	check(Winner);

	// 在 EndMatch 前保存完整结果，后续复制顺序由客户端处理。
	MatchResult.Winner = Winner;
	MatchResult.WinnerPlayerId = Winner->GetPlayerId();
	MatchResult.WinnerName = Winner->GetPlayerName();
	if (MatchResult.WinnerName.IsEmpty())
	{
		MatchResult.WinnerName = FString::Printf(TEXT("Player %d"), Winner->GetPlayerId());
	}

	ForceNetUpdate();
	OnRep_MatchData();
}

void AShooterGameState::OnRep_MatchState()
{
	Super::OnRep_MatchState();
	OnMatchDataChanged.Broadcast();
}

void AShooterGameState::OnRep_MatchData()
{
	OnMatchDataChanged.Broadcast();
}
