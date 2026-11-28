// Copyright Epic Games, Inc. All Rights Reserved.

#include "ShooterGameMode.h"
#include "AI/ShooterHostile.h"
#include "Combat/HealthComponent.h"
#include "Combat/ShooterCombat.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "NetworkDemo.h"
#include "Rooms/RoomSubsystem.h"
#include "ShooterCharacter.h"
#include "ShooterGameState.h"
#include "ShooterPlayerState.h"
#include "ShooterWeapon.h"
#include "TimerManager.h"

AShooterGameMode::AShooterGameMode()
{
	GameStateClass = AShooterGameState::StaticClass();
	PlayerStateClass = AShooterPlayerState::StaticClass();
	bUseSeamlessTravel = true;
}

void AShooterGameMode::InitGameState()
{
	Super::InitGameState();

	if (AShooterGameState* ShooterGameState = GetGameState<AShooterGameState>())
	{
		ShooterGameState->SetKillGoal(KillGoal);
	}
	PublishMonsterPopulation();
}

bool AShooterGameMode::ReadyToStartMatch_Implementation()
{
	// 房主已在 Lobby 授权本轮。等待仍在房间的成员完成加载再启动战斗。
	const FRoomState& Room = GetRooms().GetRoom();
	return Room.bRoundActive && Room.Members.Num() >= FRoomState::MinPlayers && NumPlayers >= Room.Members.Num();
}

void AShooterGameMode::StartMatch()
{
	if (GetMatchState() == MatchState::WaitingToStart && ReadyToStartMatch_Implementation())
	{
		Super::StartMatch();
	}
}

void AShooterGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty())
	{
		ErrorMessage = TEXT("对局正在进行或结算，请返回主菜单稍后再加入。");
	}
}

APlayerController* AShooterGameMode::Login(UPlayer*, ENetRole, const FString&,
	const FString&, const FUniqueNetIdRepl&, FString& ErrorMessage)
{
	// 已在房间的玩家走 Seamless Travel，只有新连接会走 Login。
	ErrorMessage = TEXT("对局正在进行或结算，请返回主菜单稍后再加入。");
	return nullptr;
}

void AShooterGameMode::Logout(AController* Exiting)
{
	if (const APlayerState* State = Exiting->GetPlayerState<APlayerState>())
	{
		GetRooms().RemoveMember(State->GetPlayerId());
	}
	const TWeakObjectPtr<AController> WeakPlayer(Exiting);
	if (FTimerHandle* Timer = RestartTimers.Find(WeakPlayer))
	{
		GetWorldTimerManager().ClearTimer(*Timer);
		RestartTimers.Remove(WeakPlayer);
	}

	Super::Logout(Exiting);
	GetWorldTimerManager().SetTimerForNextTick(this, &AShooterGameMode::CheckRoomPopulation);
}

void AShooterGameMode::PostSeamlessTravel()
{
	Super::PostSeamlessTravel();
	GetWorldTimerManager().SetTimerForNextTick(this, &AShooterGameMode::CheckRoomPopulation);
}

URoomSubsystem& AShooterGameMode::GetRooms() const
{
	return *GetGameInstance()->GetSubsystem<URoomSubsystem>();
}

void AShooterGameMode::CheckRoomPopulation()
{
	const FRoomState& Room = GetRooms().GetRoom();
	if (!Room.bRoundActive || Room.Members.Num() >= FRoomState::MinPlayers || bReturningToRoom)
	{
		return;
	}

	// 掉线后不足两人无法继续 PvP。已公布的结果仍保留原有展示时间。
	if (IsMatchInProgress())
	{
		EndMatch();
		RequestReturnToRoom();
	}
	else if (GetMatchState() == MatchState::WaitingToStart || Room.Members.IsEmpty())
	{
		RequestReturnToRoom();
	}
}

void AShooterGameMode::HandleDamageResolved(const FShooterDamageResult& Result)
{
	if (!IsMatchInProgress())
	{
		return;
	}

	// Monster 命中先于致死检查处理，所以普通命中也能回血，并直接跳过真人计分。
	if (Cast<AShooterMonster>(Result.Victim.Get()))
	{
		ApplyMonsterLifeSteal(Result);
		return;
	}

	if (!Result.bKilled)
	{
		return;
	}

	const AShooterCharacter* VictimPawn = Cast<AShooterCharacter>(Result.Victim.Get());
	AShooterPlayerState* Victim = VictimPawn ? VictimPawn->GetPlayerState<AShooterPlayerState>() : nullptr;
	if (!IsValid(Victim) || !Victim->IsMatchParticipant())
	{
		return;
	}

	// 真人死亡总是计入死亡数，击杀分另行校验来源。
	Victim->RecordDeath();

	// 使用发射时记录的 PlayerState，射手换 Pawn 后仍能归因。
	AShooterPlayerState* Killer = Cast<AShooterPlayerState>(Result.Source.PlayerState.Get());
	AShooterGameState* ShooterGameState = GetGameState<AShooterGameState>();
	if (Result.Source.Role != EShooterCombatRole::Player || !IsValid(Killer) || Killer == Victim ||
		!Killer->IsMatchParticipant() || !ShooterGameState || !ShooterGameState->PlayerArray.Contains(Killer))
	{
		return;
	}

	// 先提交最终战绩和赢家，再结束对局。随后触发的死亡回调将跳过复活。
	Killer->RecordKill();
	if (Killer->GetKillCount() >= ShooterGameState->GetKillGoal())
	{
		ShooterGameState->SetWinner(Killer);
		EndMatch();
	}
}

void AShooterGameMode::ApplyMonsterLifeSteal(const FShooterDamageResult& Result) const
{
	if (Result.AppliedDamage <= 0.0f || Result.Source.Role != EShooterCombatRole::Player || LifeStealRate <= 0.0f)
	{
		return;
	}

	const AShooterPlayerState* ShooterState = Cast<AShooterPlayerState>(Result.Source.PlayerState.Get());
	const APlayerController* Player = Cast<APlayerController>(Result.Source.Controller.Get());
	const AShooterCharacter* Attacker = Cast<AShooterCharacter>(Result.Source.Attacker.Get());
	const AShooterGameState* ShooterGameState = GetGameState<AShooterGameState>();

	// 投射物记录的是发射时的 Pawn。延迟命中不会给复活后的新 Pawn 回血。
	if (IsValid(Attacker) && IsValid(Player) && IsValid(ShooterState) && ShooterState->IsMatchParticipant() &&
		Player->GetPawn() == Attacker && Player->GetPlayerState<AShooterPlayerState>() == ShooterState &&
		ShooterGameState && ShooterGameState->PlayerArray.Contains(ShooterState))
	{
		// AppliedDamage 已截断溢出伤害，Heal 负责满血上限与死亡保护。
		Attacker->GetHealthComponent()->Heal(Result.AppliedDamage * LifeStealRate);
	}
}

int32 AShooterGameMode::GetAvailableMonsterSlots() const
{
	return bClearingMonsters || HasMatchEnded() ? 0 : FMath::Max(0, FMath::Max(0, MonsterLimit) - LivingMonsters.Num());
}

bool AShooterGameMode::RegisterMonster(AShooterMonster& Monster)
{
	const TWeakObjectPtr<AShooterMonster> Entry(&Monster);
	if (LivingMonsters.Contains(Entry))
	{
		return true;
	}
	if (!Monster.IsAlive() || GetAvailableMonsterSlots() <= 0)
	{
		return false;
	}

	LivingMonsters.Add(Entry);
	PublishMonsterPopulation();
	return true;
}

void AShooterGameMode::UnregisterMonster(AShooterMonster& Monster)
{
	// 死亡先释放名额，随后 EndPlay 再次进入时集合已无此对象。
	if (LivingMonsters.Remove(TWeakObjectPtr<AShooterMonster>(&Monster)) > 0 && !bClearingMonsters)
	{
		PublishMonsterPopulation();
	}
}

void AShooterGameMode::PublishMonsterPopulation()
{
	if (AShooterGameState* ShooterGameState = GetGameState<AShooterGameState>())
	{
		ShooterGameState->SetMonsterPopulation(LivingMonsters.Num(), FMath::Max(0, MonsterLimit));
	}
}

void AShooterGameMode::ClearMonsters()
{
	if (bClearingMonsters)
	{
		return;
	}

	{
		// 清场期间拒绝重入生成。死亡后仍在播放表现的尸体也一并销毁。
		TGuardValue<bool> ClearingGuard(bClearingMonsters, true);
		for (TActorIterator<AShooterMonster> Monster(GetWorld()); Monster; ++Monster)
		{
			Monster->Destroy();
		}
	}
	// 清场期间每次 EndPlay 只移除实例，整批结束后统一发布数量。
	PublishMonsterPopulation();
}

void AShooterGameMode::QueuePlayerRestart(AController* Player, float Delay)
{
	if (!IsMatchInProgress() || !IsValid(Player))
	{
		return;
	}

	const TWeakObjectPtr<AController> WeakPlayer(Player);
	FTimerHandle& Timer = RestartTimers.FindOrAdd(WeakPlayer);
	const FTimerDelegate Callback = FTimerDelegate::CreateUObject(this, &AShooterGameMode::RestartAfterDelay, WeakPlayer);
	if (Delay > 0.0f)
	{
		GetWorldTimerManager().SetTimer(Timer, Callback, Delay, false);
	}
	else
	{
		// 等当前伤害调用结束后再销毁尸体。
		GetWorldTimerManager().ClearTimer(Timer);
		Timer = GetWorldTimerManager().SetTimerForNextTick(Callback);
	}
}

void AShooterGameMode::RestartAfterDelay(TWeakObjectPtr<AController> WeakPlayer)
{
	RestartTimers.Remove(WeakPlayer);
	APlayerController* Player = Cast<APlayerController>(WeakPlayer.Get());
	if (!IsValid(Player) || !PlayerCanRestart(Player))
	{
		return;
	}

	// 只清理尸体，保留控制器和 PlayerState 上的战绩。
	if (AShooterCharacter* Pawn = Cast<AShooterCharacter>(Player->GetPawn()); Pawn && Pawn->IsDead())
	{
		Pawn->Destroy();
	}

	RestartPlayer(Player);
}

void AShooterGameMode::RestartPlayer(AController* NewPlayer)
{
	APlayerController* Player = Cast<APlayerController>(NewPlayer);
	if (!IsValid(Player) || Player->GetPawn() || !PlayerCanRestart(Player))
	{
		return;
	}

	// 初次出生和复活都使用 UE 的随机空闲 PlayerStart 选择。
	if (AActor* Start = ChoosePlayerStart(Player))
	{
		RestartPlayerAtPlayerStart(Player, Start);
	}
	else
	{
		FailedToRestartPlayer(Player);
	}
}

void AShooterGameMode::FailedToRestartPlayer(AController* NewPlayer)
{
	Super::FailedToRestartPlayer(NewPlayer);
	// 出生点暂时被占用时稍后重试。
	QueuePlayerRestart(NewPlayer, 0.5f);
}

void AShooterGameMode::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();

	// 场景预放置的 AI 可以先完成 Possess，等对局开始后再运行 StateTree。
	for (TActorIterator<AShooterHostile> Hostile(GetWorld()); Hostile; ++Hostile)
	{
		Hostile->StartMatchAI();
	}
}

void AShooterGameMode::HandleMatchHasEnded()
{
	// 取消待执行的复活和出生重试，停止连发。
	for (auto& Entry : RestartTimers)
	{
		GetWorldTimerManager().ClearTimer(Entry.Value);
	}
	RestartTimers.Reset();

	for (TActorIterator<AShooterWeapon> Weapon(GetWorld()); Weapon; ++Weapon)
	{
		Weapon->StopFiring();
	}

	for (TActorIterator<AShooterHostile> Hostile(GetWorld()); Hostile; ++Hostile)
	{
		Hostile->StopMatchAI();
	}

	ClearMonsters();
	Super::HandleMatchHasEnded();

	if (ReturnToRoomDelay > 0.0f)
	{
		GetWorldTimerManager().SetTimer(ReturnToRoomTimer, this, &AShooterGameMode::RequestReturnToRoom, ReturnToRoomDelay, false);
	}
	else
	{
		ReturnToRoomTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AShooterGameMode::RequestReturnToRoom);
	}
}

void AShooterGameMode::RequestReturnToRoom()
{
	if (!HasAuthority() || bReturningToRoom || !GetRooms().GetRoom().bRoundActive ||
		(GetMatchState() != MatchState::WaitingPostMatch && GetMatchState() != MatchState::WaitingToStart))
	{
		return;
	}

	if (GetWorld()->ServerTravel(RoomMaps::Lobby, true))
	{
		bReturningToRoom = true;
		GetWorldTimerManager().ClearTimer(ReturnToRoomTimer);
	}
	else
	{
		UE_LOG(LogNetworkDemo, Error, TEXT("Could not return to the lobby map %s."), RoomMaps::Lobby);
	}
}
