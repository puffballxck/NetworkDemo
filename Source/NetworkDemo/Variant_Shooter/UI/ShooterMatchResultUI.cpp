#include "ShooterMatchResultUI.h"
#include "Components/TextBlock.h"

void UShooterMatchResultUI::SetMatchResult(bool bLocalPlayerWon, const FString& WinnerName)
{
	if (VictoryText)
	{
		VictoryText->SetVisibility(bLocalPlayerWon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (DefeatText)
	{
		DefeatText->SetVisibility(bLocalPlayerWon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (WinnerNameText)
	{
		WinnerNameText->SetText(FText::FromString(WinnerName));
	}
}
