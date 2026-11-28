#include "RoomSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "NetworkDemoRoom"

bool FRoomState::AreGuestsReady() const
{
	for (int32 Index = 1; Index < Members.Num(); ++Index)
	{
		if (!Members[Index].bReady)
		{
			return false;
		}
	}
	return true;
}

void URoomSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (GEngine)
	{
		GEngine->OnNetworkFailure().AddUObject(this, &URoomSubsystem::HandleNetworkFailure);
		GEngine->OnTravelFailure().AddUObject(this, &URoomSubsystem::HandleTravelFailure);
	}
}

void URoomSubsystem::Deinitialize()
{
	if (GEngine)
	{
		GEngine->OnNetworkFailure().RemoveAll(this);
		GEngine->OnTravelFailure().RemoveAll(this);
	}
	Super::Deinitialize();
}

FString URoomSubsystem::GetAdmissionError(const FString& Options) const
{
	if (Room.bRoundActive)
	{
		return LOCTEXT("RoundActive", "对局正在进行或切换地图，请稍后再加入。").ToString();
	}
	if (Room.Members.Num() >= FRoomState::MaxPlayers)
	{
		return LOCTEXT("RoomFull", "房间已满，最多容纳 10 人。").ToString();
	}
	if (UGameplayStatics::ParseOption(Options, TEXT("SpectatorOnly")) == TEXT("1"))
	{
		return LOCTEXT("NoSpectators", "房间暂不支持旁观玩家。").ToString();
	}

	const FString Action = UGameplayStatics::ParseOption(Options, TEXT("RoomAction"));
	if (Action == TEXT("Create"))
	{
		return Room.Members.IsEmpty() ? FString() : LOCTEXT("RoomExists", "服务器已有房间，请选择加入房间。").ToString();
	}
	if (Action == TEXT("Join"))
	{
		return Room.Members.IsEmpty() ? LOCTEXT("NoRoom", "服务器还没有房间，请先创建房间。").ToString() : FString();
	}
	return LOCTEXT("MissingAction", "请从主菜单创建或加入房间。").ToString();
}

void URoomSubsystem::AddMember(int32 PlayerId, const FString& PlayerName, const FString& RoomName)
{
	if (Room.Members.IsEmpty())
	{
		Room.Name = RoomName;
	}
	FRoomMember& Member = Room.Members.AddDefaulted_GetRef();
	Member.PlayerId = PlayerId;
	Member.Name = PlayerName;
}

void URoomSubsystem::RemoveMember(int32 PlayerId)
{
	Room.Members.RemoveAll([PlayerId](const FRoomMember& Member) { return Member.PlayerId == PlayerId; });
	if (Room.Members.IsEmpty())
	{
		// 战斗地图仍需锁住新连接，回到 Lobby 后才允许再创建房间。
		Room.Name.Reset();
	}
	else
	{
		Room.Members[0].bReady = false;
	}
}

void URoomSubsystem::SetReady(int32 PlayerId, bool bReady)
{
	if (!Room.bRoundActive && PlayerId != Room.GetHostId())
	{
		if (FRoomMember* Member = Room.Members.FindByPredicate(
			[PlayerId](const FRoomMember& Entry) { return Entry.PlayerId == PlayerId; }))
		{
			Member->bReady = bReady;
		}
	}
}

FText URoomSubsystem::TryStartRound(int32 PlayerId, UWorld& World)
{
	if (Room.bRoundActive || World.IsInSeamlessTravel())
	{
		return LOCTEXT("AlreadyStarting", "正在切换地图，请稍候。");
	}
	if (Room.Members.IsEmpty() || PlayerId != Room.GetHostId())
	{
		return LOCTEXT("HostOnly", "只有房主可以开始对局。");
	}
	if (Room.Members.Num() < FRoomState::MinPlayers)
	{
		return LOCTEXT("MinPlayers", "至少需要 2 名玩家才能开始。");
	}
	if (!Room.AreGuestsReady())
	{
		return LOCTEXT("GuestsNotReady", "等待其他玩家准备。");
	}

	// 先锁定房间，再触发 ServerTravel，防止换图期间有新连接或重复开局。
	Room.bRoundActive = true;
	if (!World.ServerTravel(RoomMaps::Shooter, true))
	{
		Room.bRoundActive = false;
		return LOCTEXT("StartTravelFailed", "无法加载战斗地图，请检查服务器日志。");
	}
	return FText::GetEmpty();
}

void URoomSubsystem::FinishRound()
{
	Room.bRoundActive = false;
	for (FRoomMember& Member : Room.Members)
	{
		Member.bReady = false;
	}
}

void URoomSubsystem::HandleNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type, const FString& Error)
{
	// PendingNetGame 失败时可能没有 World。按 GameInstance 过滤同进程 PIE 事件。
	const FWorldContext* PendingContext = Driver ? GEngine->GetWorldContextFromPendingNetGameNetDriver(Driver) : nullptr;
	if ((World && World->GetGameInstance() == GetGameInstance() && World->GetNetMode() != NM_DedicatedServer) ||
		(PendingContext && PendingContext->OwningGameInstance == GetGameInstance()))
	{
		ReportConnectionError(Error);
	}
}

void URoomSubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type, const FString& Error)
{
	if (World && World->GetGameInstance() == GetGameInstance() && World->GetNetMode() != NM_DedicatedServer)
	{
		ReportConnectionError(Error);
	}
}

void URoomSubsystem::ReportConnectionError(const FString& Error)
{
	ConnectionError = Error.IsEmpty() ? LOCTEXT("ConnectFailed", "连接失败，请检查服务器地址和端口。") :
		FText::Format(LOCTEXT("ConnectErrorDetails", "连接失败：{0}"), FText::FromString(Error));
	OnConnectionError.Broadcast();
}

#undef LOCTEXT_NAMESPACE
