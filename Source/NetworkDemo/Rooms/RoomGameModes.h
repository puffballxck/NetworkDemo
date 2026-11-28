#pragma once

#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "RoomSubsystem.h"
#include "RoomGameModes.generated.h"

UCLASS()
class NETWORKDEMO_API AMainMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMainMenuGameMode();
};

UCLASS()
class NETWORKDEMO_API ALobbyGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	const FRoomState& GetRoom() const { return Room; }
	FSimpleMulticastDelegate OnRoomChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	friend class ALobbyGameMode;
	void SetRoom(const FRoomState& NewRoom);

	UPROPERTY(ReplicatedUsing=OnRep_Room)
	FRoomState Room;

	UFUNCTION()
	void OnRep_Room();
};

UCLASS()
class NETWORKDEMO_API ALobbyGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ALobbyGameMode();
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
		const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void PostSeamlessTravel() override;

	void SetPlayerReady(const APlayerController& Player, bool bReady);
	FText TryStartRound(const APlayerController& Player);

private:
	UPROPERTY(EditDefaultsOnly, Category="Room")
	FString RoomName = TEXT("NetworkDemo 房间");

	URoomSubsystem& GetRooms() const;
	void PublishRoom();
};
