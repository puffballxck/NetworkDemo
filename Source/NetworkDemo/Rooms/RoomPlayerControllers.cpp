#include "RoomPlayerControllers.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "RoomGameModes.h"
#include "RoomWidgets.h"
#include "ShooterPlayerState.h"

#define LOCTEXT_NAMESPACE "NetworkDemoRoomController"

void AMainMenuPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	if (!GetLocalPlayer() || Menu)
	{
		return;
	}

	Menu = CreateWidget<UMainMenuWidget>(this, UMainMenuWidget::StaticClass());
	if (!Menu || !Menu->AddToPlayerScreen())
	{
		Menu = nullptr;
		return;
	}
	bShowMouseCursor = true;
	SetInputMode(FInputModeUIOnly());

	if (URoomSubsystem* Rooms = GetGameInstance()->GetSubsystem<URoomSubsystem>())
	{
		Rooms->OnConnectionError.AddUObject(this, &AMainMenuPlayerController::ShowConnectionError);
		ShowConnectionError();
	}
}

void AMainMenuPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Menu)
	{
		if (URoomSubsystem* Rooms = GetGameInstance()->GetSubsystem<URoomSubsystem>())
		{
			Rooms->OnConnectionError.RemoveAll(this);
		}
		Menu->RemoveFromParent();
	}
	Super::EndPlay(EndPlayReason);
}

void AMainMenuPlayerController::ConnectToRoom(const FString& Address, bool bCreate)
{
	FIPv4Endpoint Endpoint;
	const FString TrimmedAddress = Address.TrimStartAndEnd();
	// Parse 使用 Atoi，校验格式避免将含有额外字符的输入当成其他地址。
	if (!FIPv4Endpoint::Parse(TrimmedAddress, Endpoint) || Endpoint.Port == 0 || Endpoint.ToString() != TrimmedAddress)
	{
		Menu->SetConnectionStatus(LOCTEXT("InvalidEndpoint", "请输入 IPv4 地址和端口，例如 127.0.0.1:7777。"), false);
		return;
	}

	GetGameInstance()->GetSubsystem<URoomSubsystem>()->ClearConnectionError();
	Menu->SetConnectionStatus(LOCTEXT("Connecting", "正在连接服务器…"), true);
	const TCHAR* Action = bCreate ? TEXT("Create") : TEXT("Join");
	ClientTravel(FString::Printf(TEXT("%s?RoomAction=%s"), *TrimmedAddress, Action), TRAVEL_Absolute);
}

void AMainMenuPlayerController::ShowConnectionError()
{
	Menu->SetConnectionStatus(GetGameInstance()->GetSubsystem<URoomSubsystem>()->GetConnectionError(), false);
}

void ALobbyPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	if (!GetLocalPlayer() || Menu)
	{
		return;
	}

	Menu = CreateWidget<ULobbyWidget>(this, ULobbyWidget::StaticClass());
	if (!Menu || !Menu->AddToPlayerScreen())
	{
		Menu = nullptr;
		return;
	}
	bShowMouseCursor = true;
	SetInputMode(FInputModeUIOnly());

	// GameState、房间快照和本地 PlayerId 可能以不同顺序到达。
	GetWorld()->GameStateSetEvent.AddUObject(this, &ALobbyPlayerController::BindRoomState);
	BindRoomState(GetWorld()->GetGameState());
}

void ALobbyPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	RefreshRoom();
}

void ALobbyPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Menu)
	{
		GetWorld()->GameStateSetEvent.RemoveAll(this);
		if (ALobbyGameState* State = LobbyState.Get())
		{
			State->OnRoomChanged.RemoveAll(this);
		}
		Menu->RemoveFromParent();
	}
	Super::EndPlay(EndPlayReason);
}

void ALobbyPlayerController::BindRoomState(AGameStateBase* GameState)
{
	if (ALobbyGameState* State = LobbyState.Get())
	{
		State->OnRoomChanged.RemoveAll(this);
	}
	LobbyState = Cast<ALobbyGameState>(GameState);
	if (ALobbyGameState* State = LobbyState.Get())
	{
		State->OnRoomChanged.AddUObject(this, &ALobbyPlayerController::RefreshRoom);
	}
	RefreshRoom();
}

void ALobbyPlayerController::RefreshRoom()
{
	if (Menu && LobbyState.IsValid())
	{
		const APlayerState* State = GetPlayerState<APlayerState>();
		Menu->SetRoom(LobbyState->GetRoom(), State ? State->GetPlayerId() : INDEX_NONE);
	}
}

void ALobbyPlayerController::ServerSetReady_Implementation(bool bReady)
{
	if (ALobbyGameMode* Mode = GetWorld()->GetAuthGameMode<ALobbyGameMode>())
	{
		Mode->SetPlayerReady(*this, bReady);
	}
}

void ALobbyPlayerController::ServerStartRound_Implementation()
{
	if (ALobbyGameMode* Mode = GetWorld()->GetAuthGameMode<ALobbyGameMode>())
	{
		const FText Error = Mode->TryStartRound(*this);
		if (!Error.IsEmpty())
		{
			ClientShowRoomError(Error);
		}
	}
}

void ALobbyPlayerController::ClientShowRoomError_Implementation(const FText& Error)
{
	if (Menu)
	{
		Menu->SetRoomError(Error);
	}
}

void ALobbyPlayerController::LeaveRoom()
{
	if (GetNetMode() == NM_Client)
	{
		GetGameInstance()->GetSubsystem<URoomSubsystem>()->ClearConnectionError();
		GEngine->HandleDisconnect(GetWorld(), GetWorld()->GetNetDriver());
	}
}

#undef LOCTEXT_NAMESPACE
