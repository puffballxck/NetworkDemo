#pragma once

#include "Blueprint/UserWidget.h"
#include "ShooterMatchResultUI.generated.h"

class UTextBlock;

/** 蓝图负责胜负文案和样式，C++ 选择显示哪一项。 */
UCLASS(Abstract)
class NETWORKDEMO_API UShooterMatchResultUI : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMatchResult(bool bLocalPlayerWon, const FString& WinnerName);

private:
	/** 两个同名文本的文案由蓝图填写，结算时切换可见性。 */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> VictoryText;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> DefeatText;

	/** 可选控件，显示 GameState 保存的获胜者名字。 */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> WinnerNameText;
};
