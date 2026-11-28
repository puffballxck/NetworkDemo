// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterWeapon.h"
#include "Combat/ShooterCombat.h"
#include "Kismet/KismetMathLibrary.h"
#include "Engine/World.h"
#include "ShooterProjectile.h"
#include "ShooterWeaponHolder.h"
#include "Components/SceneComponent.h"
#include "TimerManager.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

AShooterWeapon::AShooterWeapon()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bNetUseOwnerRelevancy = true;
	SetReplicateMovement(true);

	// create the root
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// create the first person mesh
	FirstPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("First Person Mesh"));
	FirstPersonMesh->SetupAttachment(RootComponent);

	FirstPersonMesh->SetCollisionProfileName(FName("NoCollision"));
	FirstPersonMesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
	FirstPersonMesh->bOnlyOwnerSee = true;

	// create the third person mesh
	ThirdPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Third Person Mesh"));
	ThirdPersonMesh->SetupAttachment(RootComponent);

	ThirdPersonMesh->SetCollisionProfileName(FName("NoCollision"));
	ThirdPersonMesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::WorldSpaceRepresentation);
	ThirdPersonMesh->bOwnerNoSee = true;
}

void AShooterWeapon::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		CurrentBullets = MagazineSize;
		if (AActor* WeaponOwner = GetOwner())
		{
			WeaponOwner->OnDestroyed.AddUniqueDynamic(this, &AShooterWeapon::OnOwnerDestroyed);
		}
	}

	AttachToWeaponHolder();
}

void AShooterWeapon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AShooterWeapon, CurrentBullets, COND_OwnerOnly);
}

void AShooterWeapon::OnRep_Owner()
{
	Super::OnRep_Owner();

	if (HasActorBegunPlay())
	{
		AttachToWeaponHolder();
	}
}

void AShooterWeapon::AttachToWeaponHolder()
{
	if (IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(GetOwner()))
	{
		Holder->AttachWeaponMeshes(this);
		OnRep_CurrentBullets();
	}
}

void AShooterWeapon::OnRep_CurrentBullets()
{
	if (IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(GetOwner()))
	{
		Holder->OnWeaponAmmoChanged(this);
	}
}

void AShooterWeapon::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the refire timer
	GetWorld()->GetTimerManager().ClearTimer(RefireTimer);
}

void AShooterWeapon::OnOwnerDestroyed(AActor* DestroyedActor)
{
	// ensure this weapon is destroyed when the owner is destroyed
	Destroy();
}

void AShooterWeapon::ActivateWeapon(const FName& OwnerTag)
{
	if (!HasAuthority())
	{
		return;
	}

	// save the owner tag for perception noise detection
	NoiseOwnerTag = OwnerTag;

	// unhide this weapon
	SetActorHiddenInGame(false);

	if (IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(GetOwner()))
	{
		Holder->OnWeaponActivated(this);
	}
}

void AShooterWeapon::DeactivateWeapon()
{
	if (!HasAuthority())
	{
		return;
	}

	// ensure we're no longer firing this weapon while deactivated
	StopFiring();

	// hide the weapon
	SetActorHiddenInGame(true);

	if (IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(GetOwner()))
	{
		Holder->OnWeaponDeactivated(this);
	}
}

void AShooterWeapon::StartFiring()
{
	if (!HasAuthority() || IsHidden() || !ShooterCombat::IsCombatActive(GetWorld()))
	{
		return;
	}

	bIsFiring = true;
	Fire();
}

void AShooterWeapon::StopFiring()
{
	if (!HasAuthority())
	{
		return;
	}

	// lower the firing flag
	bIsFiring = false;

	// clear the refire timer
	GetWorld()->GetTimerManager().ClearTimer(RefireTimer);
}

void AShooterWeapon::Fire()
{
	APawn* PawnOwner = Cast<APawn>(GetOwner());
	IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(PawnOwner);
	if (!HasAuthority() || !bIsFiring || IsHidden() || !Holder)
	{
		return;
	}

	// 连发回调同样受当前对局状态限制。
	if (!ShooterCombat::IsCombatActive(GetWorld()))
	{
		StopFiring();
		return;
	}

	// 请求和连发回调都遵守同一个服务器冷却时间。
	const double Now = GetWorld()->GetTimeSeconds();
	const float TimeRemaining = static_cast<float>(NextShotTime - Now);
	if (TimeRemaining > 0.0f)
	{
		if (bFullAuto)
		{
			GetWorldTimerManager().SetTimer(RefireTimer, this, &AShooterWeapon::Fire, TimeRemaining);
		}
		return;
	}

	const float ShotInterval = FMath::Max(RefireRate, UE_KINDA_SMALL_NUMBER);
	NextShotTime = Now + ShotInterval;

	FireProjectile(Holder->GetWeaponTargetLocation());

	const auto Refire = bFullAuto ? &AShooterWeapon::Fire : &AShooterWeapon::FireCooldownExpired;
	GetWorldTimerManager().SetTimer(RefireTimer, this, Refire, ShotInterval);
}

void AShooterWeapon::FireCooldownExpired()
{
	if (IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(GetOwner()))
	{
		Holder->OnSemiWeaponRefire();
	}
}

void AShooterWeapon::FireProjectile(const FVector& TargetLocation)
{
	if (CurrentBullets <= 0 || !ProjectileClass)
	{
		return;
	}

	// get the projectile transform
	FTransform ProjectileTransform = CalculateProjectileSpawnTransform(TargetLocation);
	
	// spawn the projectile
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::OverrideRootScale;
	SpawnParams.Owner = GetOwner();
	SpawnParams.Instigator = Cast<APawn>(GetOwner());

	AShooterProjectile* Projectile = GetWorld()->SpawnActor<AShooterProjectile>(ProjectileClass, ProjectileTransform, SpawnParams);

	if (!Projectile)
	{
		return;
	}

	Projectile->SetNoiseTag(NoiseOwnerTag);
	MakeNoise(ShotLoudness, SpawnParams.Instigator, GetActorLocation(), ShotNoiseRange, NoiseOwnerTag);

	// consume bullets
	--CurrentBullets;

	// if the clip is depleted, reload it
	if (CurrentBullets <= 0)
	{
		CurrentBullets = MagazineSize;
	}

	OnRep_CurrentBullets();
	MulticastPlayShotEffects();
}

void AShooterWeapon::MulticastPlayShotEffects_Implementation()
{
	if (!IsNetMode(NM_DedicatedServer))
	{
		if (IShooterWeaponHolder* Holder = Cast<IShooterWeaponHolder>(GetOwner()))
		{
			Holder->PlayFiringMontage(FiringMontage);
			Holder->AddWeaponRecoil(FiringRecoil);
		}
	}
}

FTransform AShooterWeapon::CalculateProjectileSpawnTransform(const FVector& TargetLocation) const
{
	// 联机弹道使用服务器的眼睛位置，和瞄准射线共用起点。
	FVector SpawnLoc;
	if (IsNetMode(NM_Standalone))
	{
		const FVector MuzzleLoc = FirstPersonMesh->GetSocketLocation(MuzzleSocketName);
		SpawnLoc = MuzzleLoc + (TargetLocation - MuzzleLoc).GetSafeNormal() * MuzzleOffset;
	}
	else
	{
		SpawnLoc = CastChecked<APawn>(GetOwner())->GetPawnViewLocation();
	}

	// find the aim rotation vector while applying some variance to the target 
	const FRotator AimRot = UKismetMathLibrary::FindLookAtRotation(SpawnLoc, TargetLocation + (UKismetMathLibrary::RandomUnitVector() * AimVariance));

	// return the built transform
	return FTransform(AimRot, SpawnLoc, FVector::OneVector);
}

const TSubclassOf<UAnimInstance>& AShooterWeapon::GetFirstPersonAnimInstanceClass() const
{
	return FirstPersonAnimInstanceClass;
}

const TSubclassOf<UAnimInstance>& AShooterWeapon::GetThirdPersonAnimInstanceClass() const
{
	return ThirdPersonAnimInstanceClass;
}
