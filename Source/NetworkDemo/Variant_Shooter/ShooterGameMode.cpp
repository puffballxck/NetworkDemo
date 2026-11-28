// Copyright Epic Games, Inc. All Rights Reserved.

#include "ShooterGameMode.h"
#include "AI/ShooterHostile.h"
#include "Combat/HealthComponent.h"
#include "Combat/ShooterCombat.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "ShooterCharacter.h"
#include "ShooterGameState.h"
#include "ShooterPlayerState.h"
#include "ShooterWeapon.h"
#include "TimerManager.h"

AShooterGameMode::AShooterGameMode()
{
	GameStateClass = AShooterGameState::StaticClass();
	PlayerStateClass = AShooterPlayerState::StaticClass();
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
	// NumPlayers 是已加载当前世界的真人玩家数，包含仍在等待出生的玩家。
	return GetMatchState() == MatchState::WaitingToStart && NumPlayers >= MinPlayers;
}

void AShooterGameMode::StartMatch()
{
	// 手动调用 StartMatch 也要满足开局人数。
	if (GetMatchState() == MatchState::WaitingToStart && NumPlayers >= MinPlayers)
	{
		Super::StartMatch();
	}
}

APlayerController* AShooterGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
	const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	// Login 时再次检查，防止多个连接通过 PreLogin 后把人数推过上限。
	if (GetNumPlayers() >= MaxPlayers)
	{
		ErrorMessage = TEXT("The match is full.");
		return nullptr;
	}

	return Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
}

void AShooterGameMode::Logout(AController* Exiting)
{
	const TWeakObjectPtr<AController> WeakPlayer(Exiting);
	if (FTimerHandle* Timer = RestartTimers.Find(WeakPlayer))
	{
		GetWorldTimerManager().ClearTimer(*Timer);
		RestartTimers.Remove(WeakPlayer);
	}

	Super::Logout(Exiting);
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
}

void AShooterGameMode::RequestReturnToRoom()
{
	if (HasAuthority() && GetMatchState() == MatchState::WaitingPostMatch)
	{
		BP_OnReturnToRoomRequested();
	}
}
