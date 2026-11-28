// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterPickup.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ShooterWeaponHolder.h"
#include "ShooterWeapon.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

AShooterPickup::AShooterPickup()
{
 	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	// create the root
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// create the collision sphere
	SphereCollision = CreateDefaultSubobject<USphereComponent>(TEXT("Sphere Collision"));
	SphereCollision->SetupAttachment(RootComponent);

	SphereCollision->SetRelativeLocation(FVector(0.0f, 0.0f, 84.0f));
	SphereCollision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	SphereCollision->SetCollisionObjectType(ECC_WorldStatic);
	SphereCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
	SphereCollision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	SphereCollision->bFillCollisionUnderneathForNavmesh = true;

	// subscribe to the collision overlap on the sphere
	SphereCollision->OnComponentBeginOverlap.AddDynamic(this, &AShooterPickup::OnOverlap);

	// create the mesh
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(SphereCollision);

	Mesh->SetCollisionProfileName(FName("NoCollision"));
}

void AShooterPickup::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (FWeaponTableRow* WeaponData = WeaponType.GetRow<FWeaponTableRow>(FString()))
	{
		// set the mesh
		Mesh->SetStaticMesh(WeaponData->StaticMesh.LoadSynchronous());
	}
}

void AShooterPickup::BeginPlay()
{
	if (HasAuthority())
	{
		if (const FWeaponTableRow* WeaponData = WeaponType.GetRow<FWeaponTableRow>(FString()))
		{
			WeaponClass = WeaponData->WeaponToSpawn;
		}
	}
	else
	{
		SetActorEnableCollision(false);
	}

	Super::BeginPlay();
}

void AShooterPickup::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AShooterPickup, bAvailable);
}

void AShooterPickup::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the respawn timer
	GetWorld()->GetTimerManager().ClearTimer(RespawnTimer);
}

void AShooterPickup::OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!HasAuthority() || !bAvailable || !WeaponClass)
	{
		return;
	}

	IShooterWeaponHolder* WeaponHolder = Cast<IShooterWeaponHolder>(OtherActor);
	if (!WeaponHolder || !WeaponHolder->AddWeaponClass(WeaponClass))
	{
		return;
	}

	// 成功入库后才消耗拾取物，同一帧的后续重叠将跳过。
	bAvailable = false;
	SetActorEnableCollision(false);
	OnRep_Availability();
	GetWorldTimerManager().SetTimer(RespawnTimer, this, &AShooterPickup::RespawnPickup,
		FMath::Max(RespawnTime, UE_KINDA_SMALL_NUMBER));
}

void AShooterPickup::RespawnPickup()
{
	bAvailable = true;
	OnRep_Availability();

	// 可拾取状态由服务器计时，蓝图时间轴只负责画面。
	FinishRespawn();
}

void AShooterPickup::OnRep_Availability()
{
	Mesh->SetVisibility(bAvailable, true);
	SetActorTickEnabled(bAvailable);

	if (bAvailable && !IsNetMode(NM_DedicatedServer))
	{
		BP_OnRespawn();
	}
}

void AShooterPickup::FinishRespawn()
{
	if (HasAuthority() && bAvailable)
	{
		SetActorEnableCollision(true);
	}
}
