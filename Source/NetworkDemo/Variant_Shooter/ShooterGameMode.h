// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ShooterGameMode.generated.h"

class UShooterUI;
enum class EShooterCombatRole : uint8;

/**
 *  Simple GameMode for a first person shooter game
 *  Restarts players and preserves the standalone variant's scoreboard.
 */
UCLASS(abstract)
class NETWORKDEMO_API AShooterGameMode : public AGameModeBase
{
	GENERATED_BODY()
	
protected:

	/** Type of UI widget to spawn */
	UPROPERTY(EditAnywhere, Category="Shooter")
	TSubclassOf<UShooterUI> ShooterUIClass;

	/** Pointer to the UI widget */
	UPROPERTY(Transient)
	TObjectPtr<UShooterUI> ShooterUI;

	/** 原单机 UI 的两个计分栏。 */
	int32 StandaloneScores[2] = {};

	virtual void BeginPlay() override;

public:

	/** Picks a fresh PlayerStart for initial spawn and respawn. */
	virtual void RestartPlayer(AController* NewPlayer) override;

	/** Updates the original standalone scoreboard. */
	void RecordStandaloneDeath(EShooterCombatRole DefeatedRole);
};
