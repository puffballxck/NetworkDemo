#include "AI/ShooterHostile.h"

#include "AI/ShooterHostileController.h"
#include "AI/ShooterSummonComponent.h"
#include "Combat/HealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "ShooterCharacter.h"
#include "ShooterGameMode.h"
#include "TimerManager.h"

AShooterHostile::AShooterHostile()
{
	bReplicates = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(20.0f);
	SetMinNetUpdateFrequency(5.0f);
	AIControllerClass = AShooterHostileController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;

	// 胶囊负责角色移动和投射物命中，展示网格可以自由替换。
	GetCapsuleComponent()->InitCapsuleSize(34.0f, 88.0f);
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetMesh()->SetRelativeLocation(FVector(0.0, 0.0, -88.0));
	GetMesh()->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.0, 540.0, 0.0);
	Movement->MaxWalkSpeed = 350.0f;
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
}

void AShooterHostile::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	HealthComponent->OnDeath.AddUniqueDynamic(this, &AShooterHostile::HandleDeath);
}

void AShooterHostile::StartMatchAI()
{
	if (AShooterHostileController* AI = Cast<AShooterHostileController>(GetController()))
	{
		AI->StartCombat();
	}
}

void AShooterHostile::StopMatchAI()
{
	if (AShooterHostileController* AI = Cast<AShooterHostileController>(GetController()))
	{
		AI->StopCombat();
	}
}

bool AShooterHostile::IsAlive() const
{
	return !HealthComponent->IsDead() && !IsActorBeingDestroyed();
}

float AShooterHostile::TakeDamage(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator,
	AActor* DamageCauser)
{
	return ShooterCombat::ApplyDamage(*HealthComponent, Damage, EventInstigator, DamageCauser).AppliedDamage;
}

bool AShooterHostile::IsInAttackRange(const AShooterCharacter& Target) const
{
	if (FVector::DistSquared(GetActorLocation(), Target.GetActorLocation()) > FMath::Square(AttackRange))
	{
		return false;
	}

	// 先做距离判断，再查墙体遮挡，避免跨楼层或穿墙命中。
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(ShooterHostileAttack), false, this);
	QueryParams.AddIgnoredActor(&Target);
	return !GetWorld()->LineTraceTestByChannel(GetActorLocation(), Target.GetActorLocation(), ECC_Visibility, QueryParams);
}

void AShooterHostile::TryAttack(AShooterCharacter& Target)
{
	if (!CanAttackPlayers() || !HasAuthority() || !IsAlive() || Target.IsDead() || !ShooterCombat::IsCombatActive(GetWorld()) ||
		!ShooterCombat::AreHostile(this, &Target) || GetWorld()->GetTimeSeconds() < NextAttackTime)
	{
		return;
	}

	// 攻击状态已验证距离与遮挡。冷却留在 Pawn 上，切换目标或状态时不能重置。
	NextAttackTime = GetWorld()->GetTimeSeconds() + AttackInterval;
	const FVector ToTarget = Target.GetActorLocation() - GetActorLocation();
	SetActorRotation(FRotator(0.0, ToTarget.Rotation().Yaw, 0.0));
	if (UGameplayStatics::ApplyDamage(&Target, AttackDamage, GetController(), this, nullptr) > 0.0f)
	{
		MulticastPlayAttack();
	}
}

void AShooterHostile::MulticastPlayAttack_Implementation()
{
	// 攻击表现是瞬时事件，无需占用可靠队列，命中结果通过生命组件独立复制。
	if (!IsNetMode(NM_DedicatedServer) && IsAlive())
	{
		if (AttackMontage)
		{
			PlayAnimMontage(AttackMontage);
		}
		else
		{
			// 占位网格也能显示出手反馈，缩放仅作用于客户端展示网格。
			USceneComponent* VisualMesh = GetPresentationMesh();
			if (!AttackPoseTimer.IsValid())
			{
				RestingMeshScale = VisualMesh->GetRelativeScale3D();
			}
			VisualMesh->SetRelativeScale3D(RestingMeshScale * FVector(1.16, 1.16, 0.82));
			GetWorldTimerManager().SetTimer(AttackPoseTimer, this, &AShooterHostile::ResetAttackPose, 0.12f);
		}
		BP_OnHostileAttack();
	}
}

USceneComponent* AShooterHostile::GetPresentationMesh() const
{
	return GetMesh();
}

void AShooterHostile::ResetAttackPose()
{
	GetPresentationMesh()->SetRelativeScale3D(RestingMeshScale);
	GetWorldTimerManager().ClearTimer(AttackPoseTimer);
}

void AShooterHostile::HandleDeath()
{
	if (HasAuthority())
	{
		StopMatchAI();
		// AIController 无需和尸体一起保留，也避免每次重生遗留一个 Controller。
		DetachFromControllerPendingDestroy();
		ForceNetUpdate();
	}

	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (!IsNetMode(NM_DedicatedServer))
	{
		if (AttackPoseTimer.IsValid())
		{
			ResetAttackPose();
		}
		if (DeathMontage)
		{
			PlayAnimMontage(DeathMontage);
		}
		BP_OnHostileDeath();
	}

	if (HasAuthority())
	{
		HandleServerDeath();
	}
}

void AShooterHostile::HandleServerDeath()
{
	// 给客户端留出接收死亡血量和播放表现的时间。Monster 只在这里销毁。
	SetLifeSpan(1.0f);
}

AShooterEnemy::AShooterEnemy()
{
	SummonComponent = CreateDefaultSubobject<UShooterSummonComponent>(TEXT("SummonComponent"));
}

void AShooterEnemy::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority() && !SpawnOrigin.IsSet())
	{
		SpawnOrigin = GetActorLocation();
	}
	StartMatchAI();
}

void AShooterEnemy::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RespawnTimer);
	Super::EndPlay(EndPlayReason);
}

void AShooterEnemy::StopMatchAI()
{
	Super::StopMatchAI();
	if (GetWorldTimerManager().IsTimerActive(RespawnTimer))
	{
		GetWorldTimerManager().ClearTimer(RespawnTimer);
		SetLifeSpan(1.0f);
	}
}

void AShooterEnemy::HandleServerDeath()
{
	// 任一 Enemy 死亡都会先清掉全场 Monster，包括地图预放置的实例。
	if (AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>())
	{
		GameMode->ClearMonsters();
	}

	if (SpawnOrigin.IsSet() && ShooterCombat::IsCombatActive(GetWorld()))
	{
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &AShooterEnemy::Respawn, RespawnDelay);
		return;
	}

	Super::HandleServerDeath();
}

void AShooterEnemy::Respawn()
{
	if (!ShooterCombat::IsCombatActive(GetWorld()))
	{
		Destroy();
		return;
	}

	const FVector Origin = SpawnOrigin.GetValue();
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	ANavigationData* NavData = Nav ? Nav->GetNavDataForProps(GetNavAgentPropertiesRef(), Origin) : nullptr;
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Feet = Origin - FVector(0.0, 0.0, HalfHeight);
	FNavLocation NavOrigin;
	FNavLocation Destination;
	if (NavData && Nav->ProjectPointToNavigation(Feet, NavOrigin, INVALID_NAVEXTENT, NavData) &&
		Nav->GetRandomReachablePointInRadius(NavOrigin.Location, RespawnRadius, Destination, NavData))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
		Params.CustomPreSpawnInitialization = [Origin, Radius = RespawnRadius](AActor* Actor)
		{
			// 继承初始布置点与实例半径，连续复活时搜索区域不会漂移。
			AShooterEnemy* Enemy = CastChecked<AShooterEnemy>(Actor);
			Enemy->SpawnOrigin = Origin;
			Enemy->RespawnRadius = Radius;
		};
		const FVector SpawnLocation = Destination.Location + FVector(0.0, 0.0, HalfHeight + 2.0);
		const FRotator SpawnRotation(0.0, FMath::FRandRange(-180.0f, 180.0f), 0.0);
		if (GetWorld()->SpawnActor<AShooterEnemy>(GetClass(), SpawnLocation, SpawnRotation, Params))
		{
			Destroy();
			return;
		}
	}

	// NavMesh 尚未可用或落点被占时，限频重试，避免原地堆叠。
	GetWorldTimerManager().SetTimer(RespawnTimer, this, &AShooterEnemy::Respawn, 1.0f);
}

AShooterMonster::AShooterMonster()
{
	MonsterMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MonsterMesh"));
	MonsterMesh->SetupAttachment(GetCapsuleComponent());
	MonsterMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MonsterMesh->SetCanEverAffectNavigation(false);
	HealthComponent->DefaultMaxHealth = 60.0f;
	AttackDamage = 20.0f;
}

void AShooterMonster::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>();
		// 预放置和运行时生成共用此入口，满员时该实例无需启动 AI。
		if (!GameMode || !GameMode->RegisterMonster(*this))
		{
			Destroy();
			return;
		}

		// 每次有效扣血都会提交给 GameMode，吸血包含非致命命中。
		HealthComponent->OnDamageResolved.AddUniqueDynamic(GameMode, &AShooterGameMode::HandleDamageResolved);
		// SpawnActor 中先占名额，再启动已经完成 Possess 的 AI。
		StartMatchAI();
	}
}

void AShooterMonster::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 直接销毁也要释放名额，正常死亡后再次注销由 GameMode 去重。
	if (AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>())
	{
		HealthComponent->OnDamageResolved.RemoveDynamic(GameMode, &AShooterGameMode::HandleDamageResolved);
		GameMode->UnregisterMonster(*this);
	}
	Super::EndPlay(EndPlayReason);
}

void AShooterMonster::HandleServerDeath()
{
	// 死亡表现可以继续播放，存活名额在血量归零时立即收回。
	if (AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>())
	{
		GameMode->UnregisterMonster(*this);
	}
	Super::HandleServerDeath();
}

USceneComponent* AShooterMonster::GetPresentationMesh() const
{
	return MonsterMesh;
}
