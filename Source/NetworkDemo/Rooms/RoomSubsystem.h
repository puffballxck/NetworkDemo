#pragma once

#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RoomSubsystem.generated.h"

class UNetDriver;

namespace RoomMaps
{
	inline constexpr TCHAR Lobby[] = TEXT("/Game/Rooms/L_Lobby");
	inline constexpr TCHAR Shooter[] = TEXT("/Game/Variant_Shooter/Lvl_Shooter");
}

USTRUCT()
struct FRoomMember
{
	GENERATED_BODY()

	UPROPERTY()
	int32 PlayerId = INDEX_NONE;

	UPROPERTY()
	FString Name;

	UPROPERTY()
	bool bReady = false;
};

USTRUCT()
struct FRoomState
{
	GENERATED_BODY()

	static constexpr int32 MinPlayers = 2;
	static constexpr int32 MaxPlayers = 10;

	UPROPERTY()
	FString Name;

	// 按入房顺序排列，第一名是当前房主。
	UPROPERTY()
	TArray<FRoomMember> Members;

	UPROPERTY()
	bool bRoundActive = false;

	int32 GetHostId() const { return Members.IsEmpty() ? INDEX_NONE : Members[0].PlayerId; }
	bool AreGuestsReady() const;
};

/** 同一 Dedicated Server 的房间在两张地图间共享，客户端只保存连接提示。 */
UCLASS()
class NETWORKDEMO_API URoomSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	const FRoomState& GetRoom() const { return Room; }
	FString GetAdmissionError(const FString& Options) const;
	void AddMember(int32 PlayerId, const FString& PlayerName, const FString& RoomName);
	void RemoveMember(int32 PlayerId);
	void SetReady(int32 PlayerId, bool bReady);
	FText TryStartRound(int32 PlayerId, UWorld& World);
	void FinishRound();

	const FText& GetConnectionError() const { return ConnectionError; }
	void ClearConnectionError() { ConnectionError = FText::GetEmpty(); }
	FSimpleMulticastDelegate OnConnectionError;

private:
	FRoomState Room;
	FText ConnectionError;

	void HandleNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Failure, const FString& Error);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type Failure, const FString& Error);
	void ReportConnectionError(const FString& Error);
};
