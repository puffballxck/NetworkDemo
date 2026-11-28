// Copyright Epic Games, Inc. All Rights Reserved.

#include "Variant_Shooter/ShooterGameMode.h"
#include "Combat/ShooterCombat.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "ShooterUI.h"

void AShooterGameMode::BeginPlay()
{
	Super::BeginPlay();

	// 原模板的计分界面仅用于单机模式。
	if (IsNetMode(NM_Standalone) && ShooterUIClass)
	{
		if (APlayerController* LocalPlayer = UGameplayStatics::GetPlayerController(this, 0))
		{
			ShooterUI = CreateWidget<UShooterUI>(LocalPlayer, ShooterUIClass);
			if (ShooterUI)
			{
				ShooterUI->AddToViewport(0);
			}
		}
	}
}

void AShooterGameMode::RestartPlayer(AController* NewPlayer)
{
	if (!IsValid(NewPlayer) || NewPlayer->IsPendingKillPending() || NewPlayer->GetPawn())
	{
		return;
	}

	// 每次重新选点，复用 UE 对空闲出生点的随机选择。
	if (AActor* Start = ChoosePlayerStart(NewPlayer))
	{
		RestartPlayerAtPlayerStart(NewPlayer, Start);
	}
	else if (APlayerController* Player = Cast<APlayerController>(NewPlayer); Player && !MustSpectate(Player))
	{
		FailedToRestartPlayer(NewPlayer);
	}
}

void AShooterGameMode::RecordStandaloneDeath(EShooterCombatRole DefeatedRole)
{
	if (ShooterUI)
	{
		const uint8 ScoreSlot = DefeatedRole == EShooterCombatRole::Player ? 0 : 1;
		ShooterUI->BP_UpdateScore(ScoreSlot, ++StandaloneScores[ScoreSlot]);
	}
}
