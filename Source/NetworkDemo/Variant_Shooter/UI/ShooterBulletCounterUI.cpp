// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterBulletCounterUI.h"
#include "Combat/HealthComponent.h"
#include "Components/TextBlock.h"
#include "ShooterCharacter.h"

#define LOCTEXT_NAMESPACE "ShooterHUD"

void UShooterBulletCounterUI::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsDesignTime() || !GetOwningPlayer())
	{
		return;
	}

	SetDisplayedPawn(GetOwningPlayerPawn());
}

void UShooterBulletCounterUI::NativeDestruct()
{
	UnbindCharacter();

	Super::NativeDestruct();
}

void UShooterBulletCounterUI::SetDisplayedPawn(APawn* Pawn)
{
	AShooterCharacter* Character = Cast<AShooterCharacter>(Pawn);
	if (DisplayedCharacter.Get() != Character)
	{
		UnbindCharacter();
		if (IsValid(Character))
		{
			DisplayedCharacter = Character;
			Character->OnBulletCountUpdated.AddUniqueDynamic(this, &UShooterBulletCounterUI::BP_UpdateBulletCounter);
			Character->GetHealthComponent()->OnHealthChanged.AddUniqueDynamic(this, &UShooterBulletCounterUI::OnPawnHealthChanged);
		}
	}

	// 新 Pawn 的状态可能在 HUD 开始监听前已经完成复制。
	int32 MagazineSize = 0;
	int32 BulletCount = 0;
	float HealthPercent = 0.0f;
	if (IsValid(Character))
	{
		Character->GetWeaponAmmo(MagazineSize, BulletCount);
		HealthPercent = Character->GetHealthComponent()->GetHealthPercent();
	}
	BP_UpdateBulletCounter(MagazineSize, BulletCount);
	BP_Damaged(HealthPercent);
}

void UShooterBulletCounterUI::UnbindCharacter()
{
	if (AShooterCharacter* Character = DisplayedCharacter.Get())
	{
		Character->OnBulletCountUpdated.RemoveDynamic(this, &UShooterBulletCounterUI::BP_UpdateBulletCounter);
		Character->GetHealthComponent()->OnHealthChanged.RemoveDynamic(this, &UShooterBulletCounterUI::OnPawnHealthChanged);
	}
	DisplayedCharacter.Reset();
}

void UShooterBulletCounterUI::OnPawnHealthChanged(float PreviousHealth, float CurrentHealth)
{
	if (const AShooterCharacter* Character = DisplayedCharacter.Get())
	{
		BP_Damaged(Character->GetHealthComponent()->GetHealthPercent());
	}
}

void UShooterBulletCounterUI::SetPersonalStats(int32 KillCount, int32 KillGoal, int32 DeathCount)
{
	if (PersonalStatsText)
	{
		PersonalStatsText->SetText(FText::Format(LOCTEXT("PersonalStats", "Kills: {0} / {1}   Deaths: {2}"),
			KillCount, KillGoal, DeathCount));
	}
}

#undef LOCTEXT_NAMESPACE
