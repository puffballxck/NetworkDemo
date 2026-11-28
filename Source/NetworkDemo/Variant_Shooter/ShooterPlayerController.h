// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ShooterPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class AGameStateBase;
class AShooterGameState;
class AShooterPlayerState;
class UShooterBulletCounterUI;
class UShooterMatchResultUI;
class UShooterScoreboardUI;

/**
 *  Simple PlayerController for a first person shooter game
 *  Manages input mappings
 *  Creates the local HUD and forwards possession changes.
 */
UCLASS(abstract, config="Game")
class NETWORKDEMO_API AShooterPlayerController : public APlayerController
{
	GENERATED_BODY()
	
protected:

	/** Input mapping contexts for this player */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> DefaultMappingContexts;

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> MobileExcludedMappingContexts;

	/** 在控制器蓝图中指定由输入映射资产触发的计分板动作。 */
	UPROPERTY(EditDefaultsOnly, Category="Input|Input Actions")
	TObjectPtr<UInputAction> ToggleScoreboardAction;

	/** Mobile controls widget to spawn */
	UPROPERTY(EditAnywhere, Category="Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

	/** Pointer to the mobile controls widget */
	UPROPERTY()
	TObjectPtr<UUserWidget> MobileControlsWidget;

	/** If true, the player will use UMG touch controls even if not playing on mobile platforms */
	UPROPERTY(EditAnywhere, Config, Category = "Input|Touch Controls")
	bool bForceTouchControls = false;

	/** Type of bullet counter UI widget to spawn */
	UPROPERTY(EditAnywhere, Category="Shooter|UI")
	TSubclassOf<UShooterBulletCounterUI> BulletCounterUIClass;

	/** 按 Tab 打开的本地计分板。 */
	UPROPERTY(EditDefaultsOnly, Category="Shooter|UI")
	TSubclassOf<UShooterScoreboardUI> ScoreboardUIClass;

	/** 服务器公布结果后在本地显示。 */
	UPROPERTY(EditDefaultsOnly, Category="Shooter|UI")
	TSubclassOf<UShooterMatchResultUI> MatchResultUIClass;

	/** Pointer to the bullet counter UI widget */
	UPROPERTY()
	TObjectPtr<UShooterBulletCounterUI> BulletCounterUI;

	UPROPERTY(Transient)
	TObjectPtr<UShooterScoreboardUI> ScoreboardUI;

	UPROPERTY(Transient)
	TObjectPtr<UShooterMatchResultUI> MatchResultUI;

	TWeakObjectPtr<AShooterGameState> BoundMatchGameState;

	/** Initialize input bindings */
	virtual void SetupInputComponent() override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetPawn(APawn* InPawn) override;
	virtual void OnRep_PlayerState() override;

	/** GameState 到达或替换时，切换本地界面的数据订阅。 */
	void BindMatchGameState(AGameStateBase* GameState);
	void UnbindMatchGameState();

	/** 收到复制通知后刷新个人 HUD、已打开的计分板和结算界面。 */
	void RefreshMatchUI();
	void RefreshMonsterPopulation();
	void ToggleScoreboard();
	void RefreshMatchResult(const AShooterGameState* GameState, const AShooterPlayerState* LocalState);

	/** Returns true if the player should use UMG touch controls */
	bool ShouldUseTouchControls() const;
};
