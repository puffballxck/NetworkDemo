// Copyright Epic Games, Inc. All Rights Reserved.

#include "ShooterGameMode.h"
#include "AI/ShooterHostile.h"
#include "AI/ShooterSummonComponent.h"
#include "Combat/HealthComponent.h"
#include "Combat/ShooterCombat.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NetworkDemo.h"
#include "Misc/CommandLine.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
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

void AShooterGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
#if !UE_BUILD_SHIPPING
	// A/B 对照只关闭对象池，沿用同一份 AI 和网络配置。
	if (FParse::Param(FCommandLine::Get(), TEXT("MonsterPoolBaseline")))
	{
		MonsterPoolCapacity = 0;
	}
	// 只接受 Dedicated Server 进程的启动参数，客户端的连接选项无法启用压测。
	int32 RequestedCount = 0;
	if (IsNetMode(NM_DedicatedServer) && !GetRooms().GetRoom().bRoundActive &&
		FParse::Value(FCommandLine::Get(), TEXT("MonsterStress="), RequestedCount))
	{
		MonsterStressCount = FMath::Clamp(RequestedCount, 0, 100);
		MonsterLimit = MonsterStressCount;
		FParse::Value(FCommandLine::Get(), TEXT("MonsterStressPlayers="), MonsterStressPlayers);
		MonsterStressPlayers = FMath::Clamp(MonsterStressPlayers, FRoomState::MinPlayers, FRoomState::MaxPlayers);
		FParse::Value(FCommandLine::Get(), TEXT("MonsterStressRecycleCycles="), MonsterStressRecycleCycles);
		MonsterStressRecycleCycles = MonsterStressCount > 0 ? FMath::Clamp(MonsterStressRecycleCycles, 0, 5) : 0;
	}
#endif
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
	if (IsMonsterStressRun())
	{
		return NumPlayers >= MonsterStressPlayers;
	}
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
	if (ErrorMessage.IsEmpty() && (!IsMonsterStressRun() || HasMatchStarted() || GetNumPlayers() >= MonsterStressPlayers))
	{
		ErrorMessage = TEXT("对局正在进行或结算，请返回主菜单稍后再加入。");
	}
}

APlayerController* AShooterGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
	const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	if (IsMonsterStressRun() && !HasMatchStarted() && GetNumPlayers() < MonsterStressPlayers)
	{
		return Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
	}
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

int32 AShooterGameMode::GetMonsterPoolCapacity() const
{
	return FMath::Clamp(MonsterPoolCapacity, 0, FMath::Clamp(MonsterLimit, 0, 100));
}

bool AShooterGameMode::SpawnMonster(TSubclassOf<AShooterMonster> MonsterClass, const FVector& Location, const FRotator& Rotation)
{
	if (!MonsterClass || !IsMatchInProgress() || GetAvailableMonsterSlots() <= 0)
	{
		return false;
	}

	// 只复用同一蓝图类的实例，以保留召唤者选择的组件和默认值。
	const int32 PooledIndex = IdleMonsters.FindLastByPredicate([MonsterClass](const TWeakObjectPtr<AShooterMonster>& Entry)
	{
		const AShooterMonster* Monster = Entry.Get();
		return Monster && Monster->GetClass() == MonsterClass.Get();
	});
	if (PooledIndex != INDEX_NONE)
	{
		AShooterMonster* Monster = IdleMonsters[PooledIndex].Get();
		// 先从池中取出，再执行可能触发委托的激活流程，避免重复取用同一实例。
		IdleMonsters.RemoveAtSwap(PooledIndex, 1, EAllowShrinking::No);
		if (Monster->ReactivateFromPool(Location, Rotation, *this))
		{
			return true;
		}
		Monster->Destroy();
		return false;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterSpawn);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
	if (GetMonsterPoolCapacity() > 0)
	{
		// 运行时同类实例可以复用。地图预放置的实例保留独立的配置与销毁流程。
		Params.CustomPreSpawnInitialization = [](AActor* Spawned)
		{
			CastChecked<AShooterMonster>(Spawned)->bPoolManaged = true;
		};
	}
	return IsValid(GetWorld()->SpawnActor<AShooterMonster>(MonsterClass, Location, Rotation, Params));
}

bool AShooterGameMode::TryRecycleMonster(AShooterMonster& Monster)
{
	const int32 Capacity = GetMonsterPoolCapacity();
	if (!Monster.bPoolManaged || Capacity == 0 || !IsMatchInProgress())
	{
		return false;
	}
	if (Monster.MonsterLife.Phase == EShooterMonsterLifePhase::Pooled)
	{
		return true;
	}
	if (IdleMonsters.Num() >= Capacity)
	{
		// 被外部销毁的实例可能留下失效弱引用，判满前回收这些位置。
		IdleMonsters.RemoveAllSwap([](const TWeakObjectPtr<AShooterMonster>& Entry) { return !Entry.IsValid(); });
		if (IdleMonsters.Num() >= Capacity)
		{
			return false;
		}
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterRecycle);
	// 每一代激活时重新绑定伤害委托，确保空闲实例退出本轮战斗结算。
	Monster.HealthComponent->OnDamageResolved.RemoveDynamic(this, &AShooterGameMode::HandleDamageResolved);
	Monster.DeactivateToPool();
	IdleMonsters.Add(&Monster);
	UnregisterMonster(Monster);
	return true;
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

void AShooterGameMode::ClearMonsters(bool bKeepPool)
{
	if (bClearingMonsters)
	{
		return;
	}

	{
		// Enemy 死亡时回收可复用实例。结算时清掉战斗地图中的活体、尸体和空闲实例。
		TGuardValue<bool> ClearingGuard(bClearingMonsters, true);
		if (!bKeepPool)
		{
			IdleMonsters.Reset();
		}
		for (TActorIterator<AShooterMonster> Monster(GetWorld()); Monster; ++Monster)
		{
			if (!bKeepPool || !TryRecycleMonster(**Monster))
			{
				Monster->Destroy();
			}
		}
	}
	// 回收和销毁都会注销实例，整批结束后再向 GameState 发布数量。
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
	if (IsMonsterStressRun())
	{
		BeginMonsterStressFill();
	}
}

void AShooterGameMode::BeginMonsterStressFill()
{
	MonsterStressBatchesRemaining = 100;
	FTimerManagerTimerParameters SpawnTimerParameters;
	SpawnTimerParameters.bLoop = true;
	// 低帧率下一次只补一批，避免 TimerManager 在同一帧补跑多次。
	SpawnTimerParameters.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(MonsterStressTimer, this, &AShooterGameMode::SpawnMonsterStressBatch, 0.05f, SpawnTimerParameters);
}

void AShooterGameMode::SpawnMonsterStressBatch()
{
	const int32 Missing = GetAvailableMonsterSlots();
	if (Missing == 0 || --MonsterStressBatchesRemaining < 0)
	{
		GetWorldTimerManager().ClearTimer(MonsterStressTimer);
		if (Missing == 0)
		{
			UE_LOG(LogNetworkDemo, Display, TEXT("MonsterStress ready: %d alive, %d players"), LivingMonsters.Num(), GetNumPlayers());
			if (MonsterStressRecycleCycles > 0)
			{
				GetWorldTimerManager().SetTimer(MonsterStressTimer, this, &AShooterGameMode::KillMonsterStressWave, 2.0f);
			}
		}
		else
		{
			UE_LOG(LogNetworkDemo, Warning, TEXT("MonsterStress could only spawn %d of %d monsters; check NavMesh and Enemy settings."),
				LivingMonsters.Num(), MonsterStressCount);
		}
		return;
	}

	// 复用现有 Monster 蓝图、落点检查和名额。分批生成，稳态采样无需等待召唤冷却。
	for (TActorIterator<AShooterEnemy> Enemy(GetWorld()); Enemy; ++Enemy)
	{
		if (Enemy->IsAlive())
		{
			Enemy->GetSummonComponent()->SpawnMonsters(FMath::Min(Missing, 10), 3000.0f);
			break;
		}
	}
}

void AShooterGameMode::KillMonsterStressWave()
{
	if (!IsMatchInProgress())
	{
		return;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Player = It->Get();
		AShooterCharacter* Attacker = Player ? Cast<AShooterCharacter>(Player->GetPawn()) : nullptr;
		if (!IsValid(Attacker) || Attacker->IsDead())
		{
			continue;
		}

		// 正常伤害入口覆盖吸血、死亡委托和尸体计时。快照避免遍历正在注销的集合。
		const TArray<TWeakObjectPtr<AShooterMonster>> Wave = LivingMonsters.Array();
		for (const TWeakObjectPtr<AShooterMonster>& Entry : Wave)
		{
			if (AShooterMonster* Monster = Entry.Get())
			{
				UGameplayStatics::ApplyDamage(Monster, Monster->HealthComponent->GetMaxHealth(), Player, Attacker, nullptr);
			}
		}
		--MonsterStressRecycleCycles;
		UE_LOG(LogNetworkDemo, Display, TEXT("MonsterStress recycle wave: %d targeted, %d alive, %d cycles remaining"),
			Wave.Num(), LivingMonsters.Num(), MonsterStressRecycleCycles);
		// 保留死亡表现的原有时间，待尸体销毁或入池后再补下一波。
		GetWorldTimerManager().SetTimer(MonsterStressTimer, this, &AShooterGameMode::BeginMonsterStressFill, 1.5f);
		return;
	}
	// 两名玩家可能同时等待复活，稍后再取有效射手以走正常伤害流程。
	GetWorldTimerManager().SetTimer(MonsterStressTimer, this, &AShooterGameMode::KillMonsterStressWave, 0.5f);
}

void AShooterGameMode::HandleMatchHasEnded()
{
	GetWorldTimerManager().ClearTimer(MonsterStressTimer);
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

	ClearMonsters(false);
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
