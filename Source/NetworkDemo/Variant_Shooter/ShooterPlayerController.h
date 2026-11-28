// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ShooterPlayerController.generated.h"

class UInputMappingContext;
class AShooterCharacter;
class UShooterBulletCounterUI;

/**
 *  Simple PlayerController for a first person shooter game
 *  Manages input mappings
 *  Binds the local HUD to the current pawn.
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

	/** Pointer to the bullet counter UI widget */
	UPROPERTY()
	TObjectPtr<UShooterBulletCounterUI> BulletCounterUI;

	/** 当前本地控制器已经绑定 HUD 委托的角色，换 Pawn 时用于解除旧监听 */
	TWeakObjectPtr<AShooterCharacter> BoundShooterCharacter;

	FTimerHandle SpawnRetryTimer;

	/** Initialize input bindings */
	virtual void SetupInputComponent() override;

	virtual void OnPossess(APawn* InPawn) override;
	virtual void SetPawn(APawn* InPawn) override;
	virtual void FailedToSpawnPawn() override;

	/** 为本地控制器绑定角色 HUD 委托 */
	void BindLocalCharacterDelegates(AShooterCharacter* ShooterCharacter);

	/** 解除当前角色上的 HUD 委托 */
	void UnbindLocalCharacterDelegates();

	/** 出生点暂时不可用时由服务器重试。 */
	void RetrySpawn();

	/** 收到角色弹药数量变化通知后刷新本地 HUD */
	UFUNCTION()
	void OnBulletCountUpdated(int32 MagazineSize, int32 Bullets);

	/** 收到属性组件通知后，使用当前 Pawn 的生命百分比刷新 HUD。 */
	UFUNCTION()
	void OnPawnHealthChanged(float PreviousHealth, float CurrentHealth);

	void UpdateHealthHUD(float LifePercent);

	/** Returns true if the player should use UMG touch controls */
	bool ShouldUseTouchControls() const;
};
