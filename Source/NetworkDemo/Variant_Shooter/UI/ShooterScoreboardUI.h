#pragma once

#include "Blueprint/UserWidget.h"
#include "ShooterScoreboardUI.generated.h"

class AShooterGameState;
class AShooterPlayerState;
class UTextBlock;

/** 使用三列同名 TextBlock 显示对局名单。 */
UCLASS(Abstract)
class NETWORKDEMO_API UShooterScoreboardUI : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 打开计分板或名单变化时，从当前 GameState 重建显示内容。 */
	void RefreshScoreboard(const AShooterGameState* GameState, const AShooterPlayerState* LocalState);

private:
	/** 蓝图中使用同名 TextBlock，表头由 Designer 排版。 */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerNamesText;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> KillsColumnText;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> DeathsColumnText;
};
