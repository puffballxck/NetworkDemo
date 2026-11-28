#include "AI/ShooterHostile.h"

#include "AI/ShooterHostileController.h"
#include "AI/ShooterSummonComponent.h"
#include "Animation/AnimInstance.h"
#include "Combat/HealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Net/UnrealNetwork.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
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
		MulticastPlayAttack(GetAttackPresentationLife());
	}
}

void AShooterHostile::MulticastPlayAttack_Implementation(uint32 AttackLife)
{
	// 攻击表现是瞬时事件，无需占用可靠队列，命中结果通过生命组件独立复制。
	// Actor 可以跨多次生命复用，丢弃迟到的上一代攻击表现。
	if (!IsNetMode(NM_DedicatedServer) && IsAlive() && AttackLife == GetAttackPresentationLife())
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
		if (!RetainControllerOnDeath())
		{
			DetachFromControllerPendingDestroy();
		}
		ForceNetUpdate();
	}

	ApplyDeathPresentation();
	if (HasAuthority())
	{
		HandleServerDeath();
	}
}

void AShooterHostile::ApplyDeathPresentation()
{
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
}

void AShooterHostile::ResetForNextLife()
{
	// 对象池复用不会重跑构造或 BeginPlay，显式清除旧的攻击冷却与动画。
	NextAttackTime = 0.0;
	if (AttackPoseTimer.IsValid())
	{
		ResetAttackPose();
	}
	if (UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance())
	{
		AnimInstance->Montage_Stop(0.0f);
	}
}

void AShooterHostile::HandleServerDeath()
{
	// 给客户端留出接收死亡状态和播放表现的时间。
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

bool AShooterMonster::UsesOptimizedRuntime()
{
#if !UE_BUILD_SHIPPING
	static const bool bEnabled = !FParse::Param(FCommandLine::Get(), TEXT("MonsterPerfBaseline"));
	return bEnabled;
#else
	return true;
#endif
}

bool AShooterMonster::IsAlive() const
{
	// Enemy 清场可以把尚有血量的 Monster 直接入池，生命阶段也参与存活判断。
	return MonsterLife.Phase == EShooterMonsterLifePhase::Active && Super::IsAlive();
}

void AShooterMonster::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	ActiveCapsuleCollision = GetCapsuleComponent()->GetCollisionEnabled();
	bActiveActorTick = IsActorTickEnabled();
	bActiveMovementTick = GetCharacterMovement()->IsComponentTickEnabled();
	bActiveDamageable = CanBeDamaged();
	bMeshHiddenByDefault = GetMesh()->bHiddenInGame;
	bMonsterMeshHiddenByDefault = MonsterMesh->bHiddenInGame;
}

void AShooterMonster::BeginPlay()
{
	if (GetNetMode() == NM_Client)
	{
		// 客户端的怪物代理只复现服务器移动，彼此阻挡会引入额外的扫掠和穿透修正。
		// 单独标记怪物胶囊，保留客户端对地图和玩家的碰撞。服务器继续沿用 Pawn 碰撞。
		constexpr ECollisionChannel MonsterClientProxyChannel = ECC_GameTraceChannel2;
		UCapsuleComponent* Capsule = GetCapsuleComponent();
		Capsule->SetCollisionResponseToChannel(MonsterClientProxyChannel, ECR_Ignore);
		Capsule->SetCollisionObjectType(MonsterClientProxyChannel);
	}

	Super::BeginPlay();
	if (HasAuthority())
	{
		if (UsesOptimizedRuntime())
		{
			// 本地图的交战范围内保留原生移动复制，减少远处 Monster 的更新。
			SetNetUpdateFrequency(15.0f);
			SetNetCullDistanceSquared(FMath::Square(12000.0f));
		}
		AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>();
		if (!GameMode || !RegisterActiveLife(*GameMode))
		{
			Destroy();
		}
	}
}

void AShooterMonster::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AShooterMonster, MonsterLife);
}

bool AShooterMonster::RegisterActiveLife(AShooterGameMode& GameMode)
{
	// 首次生成和池内复用都先占用名额，再开放伤害回调与 AI。
	if (!GameMode.RegisterMonster(*this))
	{
		return false;
	}
	// 每次有效扣血都会提交给 GameMode，吸血包含非致命命中。
	HealthComponent->OnDamageResolved.AddUniqueDynamic(&GameMode, &AShooterGameMode::HandleDamageResolved);
	StartMatchAI();
	return true;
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
	MonsterLife.Phase = EShooterMonsterLifePhase::Dying;
	// 死亡表现可以继续播放，存活名额在血量归零时立即收回。
	if (AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>())
	{
		GameMode->UnregisterMonster(*this);
	}
	Super::HandleServerDeath();
}

void AShooterMonster::HandleDeath()
{
	// 客户端用同一个阶段快照处理死亡和复用，避免组件血量先后顺序触发上一代的死亡表现。
	if (HasAuthority())
	{
		Super::HandleDeath();
	}
}

void AShooterMonster::LifeSpanExpired()
{
	// 复用原有的死亡表现计时。池已满或对局结束时由引擎销毁尸体。
	AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>();
	if (!GameMode || !GameMode->TryRecycleMonster(*this))
	{
		Super::LifeSpanExpired();
	}
}

void AShooterMonster::DeactivateToPool()
{
	// 清场也可能回收正在播死亡表现的实例，移除旧计时以免它在下一次激活后触发。
	SetLifeSpan(0.0f);
	MonsterLife.Phase = EShooterMonsterLifePhase::Pooled;
	if (AShooterHostileController* AI = Cast<AShooterHostileController>(GetController()))
	{
		AI->SetPoolInactive(true);
	}
	EnterPoolPresentation();
	// 让已有代理先收到失活状态，再由引擎在这些更新确认后完成休眠。
	ForceNetUpdate();
	SetNetDormancy(DORM_DormantAll);
}

bool AShooterMonster::ReactivateFromPool(const FVector& Location, const FRotator& Rotation, AShooterGameMode& GameMode)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterReactivate);
	// 先结束网络休眠再写入位置和生命状态，并趁胶囊禁用时移动到已校验的落点。
	SetNetDormancy(DORM_Awake);
	SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	++MonsterLife.Generation;
	MonsterLife.Phase = EShooterMonsterLifePhase::Active;
	HealthComponent->ResetForRespawn();
	RestoreActivePresentation();
	if (AShooterHostileController* AI = Cast<AShooterHostileController>(GetController()))
	{
		AI->SetPoolInactive(false);
	}
	if (!RegisterActiveLife(GameMode))
	{
		return false;
	}
	ForceNetUpdate();
	if (!IsNetMode(NM_DedicatedServer))
	{
		BP_OnMonsterReactivated();
	}
	return true;
}

void AShooterMonster::EnterPoolPresentation()
{
	ResetForNextLife();
	SetCanBeDamaged(false);
	SetActorTickEnabled(false);
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->DisableMovement();
	Movement->SetComponentTickEnabled(false);
	// 隐藏网格而非 Actor，保持失活包仍能通过原来的距离相关性检查。
	GetMesh()->SetHiddenInGame(true);
	MonsterMesh->SetHiddenInGame(true);
}

void AShooterMonster::RestoreActivePresentation()
{
	ResetForNextLife();
	SetCanBeDamaged(bActiveDamageable);
	SetActorTickEnabled(bActiveActorTick);
	GetCapsuleComponent()->SetCollisionEnabled(ActiveCapsuleCollision);
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->SetDefaultMovementMode();
	Movement->SetComponentTickEnabled(bActiveMovementTick);
	GetMesh()->SetHiddenInGame(bMeshHiddenByDefault);
	MonsterMesh->SetHiddenInGame(bMonsterMeshHiddenByDefault);
}

void AShooterMonster::OnRep_MonsterLife(FShooterMonsterLife PreviousLife)
{
	if (MonsterLife.Phase == EShooterMonsterLifePhase::Pooled)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterProxyPooled);
		EnterPoolPresentation();
		return;
	}
	// 复制可以跳过中间的入池状态，代次变化时也要清掉上一次的死亡表现。
	if (MonsterLife.Generation != PreviousLife.Generation)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterProxyReactivated);
		RestoreActivePresentation();
		BP_OnMonsterReactivated();
	}
	if (MonsterLife.Phase == EShooterMonsterLifePhase::Dying)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ShooterMonsterProxyDying);
		ApplyDeathPresentation();
	}
}

USceneComponent* AShooterMonster::GetPresentationMesh() const
{
	return MonsterMesh;
}
