// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterProjectile.h"
#include "Combat/HealthComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "TimerManager.h"

AShooterProjectile::AShooterProjectile()
{
	// 飞行只由 ProjectileMovement 推进，原生 Projectile 没有 Actor Tick 工作。
	PrimaryActorTick.bStartWithTickEnabled = false;

	// 允许服务器生成的 Projectile Actor 复制到客户端
	bReplicates = true;

	// 将服务器上的位置、旋转和速度等移动状态同步到客户端
	SetReplicateMovement(true);
	InitialLifeSpan = 15.0f;

	// create the collision component and assign it as the root
	RootComponent = CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("Collision Component"));

	CollisionComponent->SetSphereRadius(16.0f);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Block);
	CollisionComponent->CanCharacterStepUpOn = ECanBeCharacterBase::ECB_No;

	// create the projectile movement component. No need to attach it because it's not a Scene Component
	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Projectile Movement"));

	ProjectileMovement->InitialSpeed = 3000.0f;
	ProjectileMovement->MaxSpeed = 3000.0f;
	ProjectileMovement->bShouldBounce = true;

	// set the default damage type
	HitDamageType = UDamageType::StaticClass();
}

void AShooterProjectile::BeginPlay()
{
	if (HasAuthority())
	{
		AActor* Attacker = GetInstigator();
		if (!Attacker)
		{
			Attacker = GetOwner();
		}
		DamageSource = ShooterCombat::CaptureSource(Attacker, nullptr, this);
		CollisionComponent->IgnoreActorWhenMoving(Attacker, true);
	}
	else
	{
		// 客户端仅接收飞行位置，禁止本地碰撞影响玩家移动。
		ProjectileMovement->bSimulationEnabled = false;
		ProjectileMovement->SetComponentTickEnabled(false);
		CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	Super::BeginPlay();
}

void AShooterProjectile::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the destruction timer
	GetWorld()->GetTimerManager().ClearTimer(DestructionTimer);
}

void AShooterProjectile::NotifyHit(class UPrimitiveComponent* MyComp, AActor* Other, class UPrimitiveComponent* OtherComp, bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit)
{
	// 命中处理只允许服务器权威实例执行，客户端复制副本不重复推进 Gameplay 状态
	if (!HasAuthority() || bHit)
	{
		return;
	}

	bHit = true;

	// 结算前发射的投射物也不能在结束后产生命中效果。
	if (!ShooterCombat::IsCombatActive(GetWorld()))
	{
		Destroy();
		return;
	}

	ProjectileMovement->bSimulationEnabled = false;
	ProjectileMovement->StopMovementImmediately();
	ProjectileMovement->SetComponentTickEnabled(false);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// make AI perception noise
	MakeNoise(NoiseLoudness, GetInstigator(), GetActorLocation(), NoiseRange, NoiseTag);

	if (bExplodeOnHit)
	{
		
		// apply explosion damage centered on the projectile
		ExplosionCheck(GetActorLocation());

	} else {

		// single hit projectile. Process the collided actor
		ProcessHit(Other, OtherComp, Hit.ImpactPoint, -Hit.ImpactNormal);

	}

	MulticastProjectileHit(Hit, GetActorLocation());

	// check if we should schedule deferred destruction of the projectile
	if (DeferredDestructionTime > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(DestructionTimer, this, &AShooterProjectile::OnDeferredDestruction, DeferredDestructionTime, false);

	} else {

		// destroy the projectile right away
		Destroy();
	}
}

void AShooterProjectile::MulticastProjectileHit_Implementation(const FHitResult& Hit, FVector_NetQuantize ProjectileLocation)
{
	if (!HasAuthority())
	{
		// 爆炸蓝图使用投射物位置生成特效，先对齐服务器命中点。
		SetActorLocation(ProjectileLocation);
	}

	BP_OnProjectileHit(Hit);

	if (!HasAuthority())
	{
		CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AShooterProjectile::ExplosionCheck(const FVector& ExplosionCenter)
{
	// do a sphere overlap check look for nearby actors to damage
	TArray<FOverlapResult> Overlaps;

	FCollisionShape OverlapShape;
	OverlapShape.SetSphere(ExplosionRadius);

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);
	QueryParams.AddIgnoredActor(DamageSource.Attacker.Get());

	GetWorld()->OverlapMultiByObjectType(Overlaps, ExplosionCenter, FQuat::Identity, ObjectParams, OverlapShape, QueryParams);

	TArray<AActor*> DamagedActors;

	// process the overlap results
	for (const FOverlapResult& CurrentOverlap : Overlaps)
	{
		// overlaps may return the same actor multiple times per each component overlapped
		// ensure we only damage each actor once by adding it to a damaged list
		AActor* OverlappedActor = CurrentOverlap.GetActor();
		if (IsValid(OverlappedActor) && !DamagedActors.Contains(OverlappedActor))
		{
			DamagedActors.Add(OverlappedActor);

			// apply physics force away from the explosion
			const FVector ExplosionDir = OverlappedActor->GetActorLocation() - ExplosionCenter;

			// push and/or damage the overlapped actor
			ProcessHit(OverlappedActor, CurrentOverlap.GetComponent(), ExplosionCenter, ExplosionDir.GetSafeNormal());
		}
			
	}
}

void AShooterProjectile::ProcessHit(AActor* HitActor, UPrimitiveComponent* HitComp, const FVector& HitLocation, const FVector& HitDirection)
{
	// 同一次爆炸中，先结算的目标可能已让对局结束。
	if (!ShooterCombat::IsCombatActive(GetWorld()))
	{
		return;
	}

	// 伤害目标可以是普通 Pawn，只要它接入公共属性组件。
	if (IsValid(HitActor) && HitActor->FindComponentByClass<UHealthComponent>())
	{
		UGameplayStatics::ApplyDamage(HitActor, HitDamage, DamageSource.Controller.Get(), this, HitDamageType);
	}

	// have we hit a physics object?
	if (IsValid(HitComp) && HitComp->IsSimulatingPhysics())
	{
		// give some physics impulse to the object
		HitComp->AddImpulseAtLocation(HitDirection * PhysicsForce, HitLocation);
	}
}

void AShooterProjectile::OnDeferredDestruction()
{
	// destroy this actor
	Destroy();
}

void AShooterProjectile::SetNoiseTag(const FName& Tag)
{
	NoiseTag = Tag;
}
