#pragma once

#include "Components/ActorComponent.h"
#include "ShooterSummonComponent.generated.h"

class AShooterMonster;

/** 由 Enemy 的 StateTree 驱动，在服务端寻找落点并召唤一批 Monster。 */
UCLASS(ClassGroup=(Shooter))
class NETWORKDEMO_API UShooterSummonComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UShooterSummonComponent();
	/** StateTree 可以在每次更新时调用，组件按服务器时间决定是否尝试下一波。 */
	void TrySummon();

private:
	friend class AShooterGameMode;
	void SpawnMonsters(int32 Count, float Radius);

	/** 使用所选蓝图自己的胶囊尺寸和碰撞配置检查出生点。 */
	UPROPERTY(EditDefaultsOnly, Category="Summon")
	TSubclassOf<AShooterMonster> MonsterClass;

	/** 单波尝试生成的上限，还受全场名额和可用落点限制。 */
	UPROPERTY(EditDefaultsOnly, Category="Summon", meta=(ClampMin="1"))
	int32 SummonCount = 5;

	UPROPERTY(EditDefaultsOnly, Category="Summon", meta=(ClampMin="0.1", Units="s"))
	float Cooldown = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category="Summon", meta=(ClampMin="1.0", Units="cm"))
	float SummonRadius = 500.0f;

	/** 每个 Enemy 独立计时，新复活的 Enemy 可以在第一次 StateTree 更新时尝试召唤。 */
	double NextSummonTime = 0.0;
};
