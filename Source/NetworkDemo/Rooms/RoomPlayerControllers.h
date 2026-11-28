#pragma once

#include "GameFramework/PlayerController.h"
#include "RoomPlayerControllers.generated.h"

class ALobbyGameState;
class ULobbyWidget;
class UMainMenuWidget;

UCLASS()
class NETWORKDEMO_API AMainMenuPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	void ConnectToRoom(const FString& Address, bool bCreate);

protected:
	virtual void ReceivedPlayer() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMainMenuWidget> Menu;

	void ShowConnectionError();
};

UCLASS()
class NETWORKDEMO_API ALobbyPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	void LeaveRoom();

	UFUNCTION(Server, Reliable)
	void ServerSetReady(bool bReady);

	UFUNCTION(Server, Reliable)
	void ServerStartRound();

protected:
	virtual void ReceivedPlayer() override;
	virtual void OnRep_PlayerState() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<ULobbyWidget> Menu;

	TWeakObjectPtr<ALobbyGameState> LobbyState;

	void BindRoomState(AGameStateBase* GameState);
	void RefreshRoom();

	UFUNCTION(Client, Reliable)
	void ClientShowRoomError(const FText& Error);
};
