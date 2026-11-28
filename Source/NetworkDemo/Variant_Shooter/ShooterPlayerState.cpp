#include "ShooterPlayerState.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "Rooms/RoomGameModes.h"
#include "ShooterGameState.h"

bool AShooterPlayerState::IsMatchParticipant() const
{
	return !IsInactive() && !IsABot() && !IsOnlyASpectator();
}

void AShooterPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AShooterPlayerState, KillCount);
	DOREPLIFETIME(AShooterPlayerState, DeathCount);
}

void AShooterPlayerState::RecordKill()
{
	check(HasAuthority());
	++KillCount;
	ForceNetUpdate();
	OnRep_MatchStats();
}

void AShooterPlayerState::RecordDeath()
{
	check(HasAuthority());
	++DeathCount;
	ForceNetUpdate();
	OnRep_MatchStats();
}

void AShooterPlayerState::OnRep_PlayerName()
{
	Super::OnRep_PlayerName();
	OnRep_MatchStats();
}

void AShooterPlayerState::OnRep_PlayerId()
{
	Super::OnRep_PlayerId();
	// 本地身份晚于结算数据到达时，重新尝试显示胜负。
	OnRep_MatchStats();
	if (ALobbyGameState* LobbyState = GetWorld()->GetGameState<ALobbyGameState>())
	{
		LobbyState->OnRoomChanged.Broadcast();
	}
}

void AShooterPlayerState::OnRep_MatchStats()
{
	if (AShooterGameState* GameState = GetWorld()->GetGameState<AShooterGameState>())
	{
		GameState->OnMatchDataChanged.Broadcast();
	}
}
