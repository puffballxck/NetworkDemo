#include "AI/ShooterSummonComponent.h"

#include "AI/ShooterHostile.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ShooterGameMode.h"

UShooterSummonComponent::UShooterSummonComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UShooterSummonComponent::TrySummon()
{
	UWorld* World = GetWorld();
	const AShooterEnemy* Enemy = Cast<AShooterEnemy>(GetOwner());
	AShooterGameMode* GameMode = World ? World->GetAuthGameMode<AShooterGameMode>() : nullptr;
	if (!Enemy || !Enemy->HasAuthority() || !Enemy->IsAlive() || !GameMode || !GameMode->IsMatchInProgress() ||
		GameMode->IsMonsterStressRun() || !MonsterClass || SummonCount <= 0 || World->GetTimeSeconds() < NextSummonTime)
	{
		return;
	}

	// 即使满员或找不到落点，也等到下一波，避免持续查询 NavMesh。
	NextSummonTime = World->GetTimeSeconds() + Cooldown;
	SpawnMonsters(SummonCount, SummonRadius);
}

void UShooterSummonComponent::SpawnMonsters(int32 Count, float Radius)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterSummonWave);
	UWorld* World = GetWorld();
	const AShooterEnemy* Enemy = CastChecked<AShooterEnemy>(GetOwner());
	AShooterGameMode* GameMode = World->GetAuthGameMode<AShooterGameMode>();
	if (!MonsterClass || !GameMode || !GameMode->IsMatchInProgress())
	{
		return;
	}

	// 这里仅读取余量，生成和复用都在激活成功时占用名额。
	const int32 WaveSize = FMath::Min(Count, GameMode->GetAvailableMonsterSlots());
	if (WaveSize == 0)
	{
		return;
	}

	// 从脚底投影到 NavMesh，以便随机采样时限定在召唤者可到达的区域。
	const FVector Origin = Enemy->GetNavAgentLocation();
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	ANavigationData* NavData = Nav ? Nav->GetNavDataForProps(Enemy->GetNavAgentPropertiesRef(), Origin) : nullptr;
	FNavLocation NavOrigin;
	if (!NavData || !Nav->ProjectPointToNavigation(Origin, NavOrigin, INVALID_NAVEXTENT, NavData))
	{
		return;
	}

	const UCapsuleComponent& Capsule = *MonsterClass.GetDefaultObject()->GetCapsuleComponent();
	const float HalfHeight = Capsule.GetScaledCapsuleHalfHeight();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule.GetScaledCapsuleRadius(), HalfHeight);
	const FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(ShooterSummon), false);
	// 导航点在地面，生成坐标在胶囊中心，额外留出少量地面间隙。
	const FVector CapsuleOffset(0.0, 0.0, HalfHeight + 2.0);
	// 每次尝试后重新读名额，确保一批也遵守对局状态和人数上限。
	for (int32 Slot = 0; Slot < WaveSize && GameMode->GetAvailableMonsterSlots() > 0 &&
		Enemy->IsAlive() && GameMode->IsMatchInProgress(); ++Slot)
	{
		// 每个名额最多试三个点。召唤者、玩家和已生成的 Monster 都参与碰撞检查。
		for (int32 Attempt = 0; Attempt < 3; ++Attempt)
		{
			FNavLocation Candidate;
			// 投影可能偏离召唤者的真实位置，再用真实位置校验水平半径。
			if (!Nav->GetRandomReachablePointInRadius(NavOrigin.Location, Radius, Candidate, NavData) ||
				FVector::DistSquared2D(Origin, Candidate.Location) > FMath::Square(Radius))
			{
				continue;
			}

			const FVector SpawnLocation = Candidate.Location + CapsuleOffset;
			// 冷生成和复用共用这次碰撞检查，复用的胶囊会在移到这里后恢复碰撞。
			if (World->OverlapBlockingTestByProfile(SpawnLocation, FQuat::Identity, Capsule.GetCollisionProfileName(), Shape, QueryParams))
			{
				continue;
			}

			const FRotator Rotation(0.0, FMath::FRandRange(-180.0f, 180.0f), 0.0);
			if (GameMode->SpawnMonster(MonsterClass, SpawnLocation, Rotation))
			{
				break;
			}
		}
	}
}
