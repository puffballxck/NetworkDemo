// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ShooterBulletCounterUI.generated.h"

class AShooterCharacter;
class UProgressBar;
class UTextBlock;

/**
 *  本地战斗 HUD，蓝图提供布局，C++ 更新显示数据。
 */
UCLASS(abstract)
class NETWORKDEMO_API UShooterBulletCounterUI : public UUserWidget
{
	GENERATED_BODY()
	
public:

	/** Allows Blueprint to update sub-widgets with the new bullet count */
	UFUNCTION(BlueprintImplementableEvent, Category="Shooter", meta=(DisplayName = "UpdateBulletCounter"))
	void BP_UpdateBulletCounter(int32 MagazineSize, int32 BulletCount);

	/** Allows Blueprint to update sub-widgets with the new life total and play a damage effect on the HUD */
	UFUNCTION(BlueprintImplementableEvent, Category="Shooter", meta=(DisplayName = "Damaged"))
	void BP_Damaged(float LifePercent);

	/** 控制器在本地 Pawn 切换后转发通知。 */
	void SetDisplayedPawn(APawn* Pawn);

	/** 使用控制器收到的复制数据刷新个人战绩文本。 */
	void SetPersonalStats(int32 KillCount, int32 KillGoal, int32 DeathCount);

	/** 根据 GameState 已复制的数量和上限更新本地 HUD。 */
	void SetMonsterPopulation(int32 Count, int32 Limit);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	/** 在现有 Widget Blueprint 中放置同名 TextBlock 即可接入。 */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> PersonalStatsText;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> MonsterCountText;

	/** 缓存 Designer 已有的血条，治疗时跳过受击动画。 */
	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> DisplayedLifeBar;

	TWeakObjectPtr<AShooterCharacter> DisplayedCharacter;

	void UnbindCharacter();

	UFUNCTION()
	void OnPawnHealthChanged(float PreviousHealth, float CurrentHealth);
};
