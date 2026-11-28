// Copyright Epic Games, Inc. All Rights Reserved.

#include "Variant_Shooter/ShooterPlayerController.h"
#include "Combat/HealthComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "InputMappingContext.h"
#include "NetworkDemo.h"
#include "ShooterBulletCounterUI.h"
#include "ShooterCharacter.h"
#include "TimerManager.h"
#include "Widgets/Input/SVirtualJoystick.h"

void AShooterPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}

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

	// HUD 创建时，Pawn 及其属性可能已经同步完成。
	BindLocalCharacterDelegates(Cast<AShooterCharacter>(GetPawn()));
}

void AShooterPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (GetPawn())
	{
		GetWorldTimerManager().ClearTimer(SpawnRetryTimer);
	}
}

void AShooterPlayerController::SetPawn(APawn* InPawn)
{
	Super::SetPawn(InPawn);

	// 占有、取消占有和客户端的 Pawn 复制都经过这里。
	if (GetLocalPlayer())
	{
		BindLocalCharacterDelegates(Cast<AShooterCharacter>(InPawn));
	}
}

void AShooterPlayerController::FailedToSpawnPawn()
{
	Super::FailedToSpawnPawn();

	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(SpawnRetryTimer, this, &AShooterPlayerController::RetrySpawn, 0.5f);
	}
}

void AShooterPlayerController::RetrySpawn()
{
	if (AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
		GameMode && !GetPawn() && GameMode->PlayerCanRestart(this))
	{
		GameMode->RestartPlayer(this);
	}
}

void AShooterPlayerController::BindLocalCharacterDelegates(AShooterCharacter* ShooterCharacter)
{
	if (BoundShooterCharacter.Get() != ShooterCharacter)
	{
		UnbindLocalCharacterDelegates();
	}

	int32 MagazineSize = 0;
	int32 Bullets = 0;
	float HealthPercent = 0.0f;
	if (IsValid(ShooterCharacter))
	{
		BoundShooterCharacter = ShooterCharacter;
		ShooterCharacter->OnBulletCountUpdated.AddUniqueDynamic(this, &AShooterPlayerController::OnBulletCountUpdated);

		UHealthComponent* Health = ShooterCharacter->GetHealthComponent();
		Health->OnHealthChanged.AddUniqueDynamic(this, &AShooterPlayerController::OnPawnHealthChanged);
		ShooterCharacter->GetWeaponAmmo(MagazineSize, Bullets);
		HealthPercent = Health->GetHealthPercent();
	}

	OnBulletCountUpdated(MagazineSize, Bullets);
	UpdateHealthHUD(HealthPercent);
}

void AShooterPlayerController::UnbindLocalCharacterDelegates()
{
	if (AShooterCharacter* ShooterCharacter = BoundShooterCharacter.Get())
	{
		ShooterCharacter->OnBulletCountUpdated.RemoveDynamic(this, &AShooterPlayerController::OnBulletCountUpdated);
		ShooterCharacter->GetHealthComponent()->OnHealthChanged.RemoveDynamic(this, &AShooterPlayerController::OnPawnHealthChanged);
	}

	BoundShooterCharacter.Reset();
}

void AShooterPlayerController::OnBulletCountUpdated(int32 MagazineSize, int32 Bullets)
{
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->BP_UpdateBulletCounter(MagazineSize, Bullets);
	}
}

void AShooterPlayerController::OnPawnHealthChanged(float PreviousHealth, float CurrentHealth)
{
	if (const AShooterCharacter* ShooterCharacter = BoundShooterCharacter.Get())
	{
		UpdateHealthHUD(ShooterCharacter->GetHealthComponent()->GetHealthPercent());
	}
}

void AShooterPlayerController::UpdateHealthHUD(float LifePercent)
{
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->BP_Damaged(LifePercent);
	}
}

bool AShooterPlayerController::ShouldUseTouchControls() const
{
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}
