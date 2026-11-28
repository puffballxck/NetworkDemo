#include "RoomGameModes.h"

#include "Net/UnrealNetwork.h"
#include "RoomPlayerControllers.h"
#include "ShooterPlayerState.h"

AMainMenuGameMode::AMainMenuGameMode()
{
	PlayerControllerClass = AMainMenuPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
	bStartPlayersAsSpectators = true;
}

void ALobbyGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ALobbyGameState, Room);
}

void ALobbyGameState::SetRoom(const FRoomState& NewRoom)
{
	Room = NewRoom;
	ForceNetUpdate();
	OnRep_Room();
}

void ALobbyGameState::OnRep_Room()
{
	OnRoomChanged.Broadcast();
}

ALobbyGameMode::ALobbyGameMode()
{
	GameStateClass = ALobbyGameState::StaticClass();
	PlayerControllerClass = ALobbyPlayerController::StaticClass();
	PlayerStateClass = AShooterPlayerState::StaticClass();
	DefaultPawnClass = nullptr;
	bStartPlayersAsSpectators = true;
	bUseSeamlessTravel = true;
}

void ALobbyGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty())
	{
		ErrorMessage = GetRooms().GetAdmissionError(Options);
	}
}

APlayerController* ALobbyGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
	const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	// 多个请求可能先后通过 PreLogin。真正建立连接时按当前房间再检查一次。
	ErrorMessage = GetRooms().GetAdmissionError(Options);
	return ErrorMessage.IsEmpty() ? Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage) : nullptr;
}

void ALobbyGameMode::PostLogin(APlayerController* NewPlayer)
{
	const APlayerState* State = NewPlayer->GetPlayerState<APlayerState>();
	check(State);
	GetRooms().AddMember(State->GetPlayerId(), State->GetPlayerName(), RoomName);
	Super::PostLogin(NewPlayer);
	PublishRoom();
}

void ALobbyGameMode::Logout(AController* Exiting)
{
	if (const APlayerState* State = Exiting->GetPlayerState<APlayerState>())
	{
		GetRooms().RemoveMember(State->GetPlayerId());
	}
	Super::Logout(Exiting);
	PublishRoom();
}

void ALobbyGameMode::PostSeamlessTravel()
{
	Super::PostSeamlessTravel();
	GetRooms().FinishRound();
	PublishRoom();
}

void ALobbyGameMode::SetPlayerReady(const APlayerController& Player, bool bReady)
{
	if (const APlayerState* State = Player.GetPlayerState<APlayerState>())
	{
		GetRooms().SetReady(State->GetPlayerId(), bReady);
		PublishRoom();
	}
}

FText ALobbyGameMode::TryStartRound(const APlayerController& Player)
{
	const APlayerState* State = Player.GetPlayerState<APlayerState>();
	const FText Error = GetRooms().TryStartRound(State ? State->GetPlayerId() : INDEX_NONE, *GetWorld());
	PublishRoom();
	return Error;
}

URoomSubsystem& ALobbyGameMode::GetRooms() const
{
	return *GetGameInstance()->GetSubsystem<URoomSubsystem>();
}

void ALobbyGameMode::PublishRoom()
{
	if (ALobbyGameState* LobbyState = GetGameState<ALobbyGameState>())
	{
		LobbyState->SetRoom(GetRooms().GetRoom());
	}
}
