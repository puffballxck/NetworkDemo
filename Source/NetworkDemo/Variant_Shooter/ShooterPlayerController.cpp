// Copyright Epic Games, Inc. All Rights Reserved.

#include "Variant_Shooter/ShooterPlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "NetworkDemo.h"
#include "ShooterBulletCounterUI.h"
#include "ShooterGameState.h"
#include "ShooterMatchResultUI.h"
#include "ShooterPlayerState.h"
#include "ShooterScoreboardUI.h"
#include "Widgets/Input/SVirtualJoystick.h"

void AShooterPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}

	bShowMouseCursor = false;
	SetInputMode(FInputModeGameOnly());
	const bool bUseTouchControls = ShouldUseTouchControls();
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
	{
		for (UInputMappingContext* Context : DefaultMappingContexts)
		{
			Subsystem->AddMappingContext(Context, 0);
		}

		if (!bUseTouchControls)
		{
			for (UInputMappingContext* Context : MobileExcludedMappingContexts)
			{
				Subsystem->AddMappingContext(Context, 0);
			}
		}
	}

	// 复用蓝图配置的 IA 和 IMC，每次按下只切换一次。
	if (UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
		EnhancedInput && ToggleScoreboardAction)
	{
		EnhancedInput->BindAction(ToggleScoreboardAction, ETriggerEvent::Started, this, &AShooterPlayerController::ToggleScoreboard);
	}

	if (bUseTouchControls && !MobileControlsWidget)
	{
		MobileControlsWidget = CreateWidget<UUserWidget>(this, MobileControlsWidgetClass);
		if (MobileControlsWidget)
		{
			MobileControlsWidget->AddToPlayerScreen(0);
		}
		else
		{
			UE_LOG(LogNetworkDemo, Error, TEXT("Could not spawn mobile controls widget."));
		}
	}

	if (!BulletCounterUI)
	{
		BulletCounterUI = CreateWidget<UShooterBulletCounterUI>(this, BulletCounterUIClass);
		if (BulletCounterUI)
		{
			BulletCounterUI->AddToPlayerScreen(0);
		}
		else
		{
			UE_LOG(LogNetworkDemo, Error, TEXT("Could not spawn bullet counter widget."));
		}
	}

	// 初始化时读一次已有数据，并监听稍后到达的 GameState 和后续复制。
	UWorld* World = GetWorld();
	World->GameStateSetEvent.RemoveAll(this);
	World->GameStateSetEvent.AddUObject(this, &AShooterPlayerController::BindMatchGameState);
	BindMatchGameState(World->GetGameState());
}

void AShooterPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GameStateSetEvent.RemoveAll(this);
	}
	UnbindMatchGameState();

	if (IsValid(MobileControlsWidget))
	{
		MobileControlsWidget->RemoveFromParent();
		MobileControlsWidget = nullptr;
	}
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->RemoveFromParent();
		BulletCounterUI = nullptr;
	}
	if (IsValid(ScoreboardUI))
	{
		ScoreboardUI->RemoveFromParent();
		ScoreboardUI = nullptr;
	}
	if (IsValid(MatchResultUI))
	{
		MatchResultUI->RemoveFromParent();
		MatchResultUI = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AShooterPlayerController::SetPawn(APawn* InPawn)
{
	Super::SetPawn(InPawn);

	// 原生占有和客户端重启 Pawn 都通过 SetPawn 更新本地 HUD。
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->SetDisplayedPawn(InPawn);
	}
}

void AShooterPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	// 名单可能早于本地 PlayerState 的引用同步。
	RefreshMatchUI();
}

void AShooterPlayerController::BindMatchGameState(AGameStateBase* GameState)
{
	UnbindMatchGameState();
	BoundMatchGameState = Cast<AShooterGameState>(GameState);
	if (AShooterGameState* ShooterState = BoundMatchGameState.Get())
	{
		ShooterState->OnMatchDataChanged.AddUObject(this, &AShooterPlayerController::RefreshMatchUI);
		ShooterState->OnMonsterPopulationChanged.AddUObject(this, &AShooterPlayerController::RefreshMonsterPopulation);
	}
	RefreshMatchUI();
	// GameState 可能在 HUD 绑定前已经收到数量，先读一次当前值。
	RefreshMonsterPopulation();
}

void AShooterPlayerController::UnbindMatchGameState()
{
	if (AShooterGameState* ShooterState = BoundMatchGameState.Get())
	{
		ShooterState->OnMatchDataChanged.RemoveAll(this);
		ShooterState->OnMonsterPopulationChanged.RemoveAll(this);
	}
	BoundMatchGameState.Reset();
}

void AShooterPlayerController::RefreshMatchUI()
{
	const AShooterGameState* GameState = BoundMatchGameState.Get();
	const AShooterPlayerState* LocalState = GetPlayerState<AShooterPlayerState>();
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->SetPersonalStats(LocalState ? LocalState->GetKillCount() : 0,
			GameState ? GameState->GetKillGoal() : 10,
			LocalState ? LocalState->GetDeathCount() : 0);
	}
	if (IsValid(ScoreboardUI) && ScoreboardUI->IsInViewport())
	{
		ScoreboardUI->RefreshScoreboard(GameState, LocalState);
	}
	RefreshMatchResult(GameState, LocalState);
}

void AShooterPlayerController::RefreshMonsterPopulation()
{
	if (const AShooterGameState* GameState = BoundMatchGameState.Get(); GameState && IsValid(BulletCounterUI))
	{
		BulletCounterUI->SetMonsterPopulation(GameState->GetMonsterCount(), GameState->GetMonsterLimit());
	}
}

void AShooterPlayerController::ToggleScoreboard()
{
	if (IsValid(ScoreboardUI) && ScoreboardUI->IsInViewport())
	{
		ScoreboardUI->RemoveFromParent();
		return;
	}

	if (!IsValid(ScoreboardUI) && ScoreboardUIClass)
	{
		ScoreboardUI = CreateWidget<UShooterScoreboardUI>(this, ScoreboardUIClass);
	}
	if (IsValid(ScoreboardUI))
	{
		// 计分板只展示数据，保留游戏窗口的输入焦点。
		ScoreboardUI->SetVisibility(ESlateVisibility::HitTestInvisible);
		ScoreboardUI->RefreshScoreboard(BoundMatchGameState.Get(), GetPlayerState<AShooterPlayerState>());
		ScoreboardUI->AddToPlayerScreen(2);
	}
}

void AShooterPlayerController::RefreshMatchResult(const AShooterGameState* GameState, const AShooterPlayerState* LocalState)
{
	if (!GameState || GameState->GetMatchPhase() != EShooterMatchPhase::Finished)
	{
		if (IsValid(MatchResultUI) && MatchResultUI->IsInViewport())
		{
			MatchResultUI->RemoveFromParent();
		}
		return;
	}

	// 阶段、胜者和本地身份可能分批到达，等齐后才显示胜负。
	const int32 WinnerId = GameState->GetWinnerPlayerId();
	if (WinnerId == INDEX_NONE || !LocalState || LocalState->GetPlayerId() <= 0)
	{
		return;
	}

	if (!IsValid(MatchResultUI) && MatchResultUIClass)
	{
		MatchResultUI = CreateWidget<UShooterMatchResultUI>(this, MatchResultUIClass);
	}
	if (IsValid(MatchResultUI))
	{
		MatchResultUI->SetMatchResult(LocalState->GetPlayerId() == WinnerId, GameState->GetWinnerName());
		if (!MatchResultUI->IsInViewport())
		{
			MatchResultUI->SetVisibility(ESlateVisibility::HitTestInvisible);
			if (MatchResultUI->AddToPlayerScreen(1) && IsValid(ScoreboardUI) && ScoreboardUI->IsInViewport())
			{
				// 首次结算优先展示胜负。之后仍可用 Tab 查看最终计分板。
				ScoreboardUI->RemoveFromParent();
			}
		}
	}
}

bool AShooterPlayerController::ShouldUseTouchControls() const
{
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}
