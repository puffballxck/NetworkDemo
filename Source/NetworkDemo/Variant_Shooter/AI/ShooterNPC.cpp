// Copyright Epic Games, Inc. All Rights Reserved.


#include "Variant_Shooter/AI/ShooterNPC.h"
#include "Combat/HealthComponent.h"
#include "ShooterWeapon.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Kismet/KismetMathLibrary.h"
#include "Engine/World.h"
#include "ShooterGameMode.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

AShooterNPC::AShooterNPC()
{
	bReplicates = true;
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
}

void AShooterNPC::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	CurrentHP = HealthComponent->GetCurrentHealth();
	HealthComponent->OnHealthChanged.AddUniqueDynamic(this, &AShooterNPC::HandleHealthChanged);
	HealthComponent->OnDeath.AddUniqueDynamic(this, &AShooterNPC::HandleDeath);
}

void AShooterNPC::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority() || HealthComponent->IsDead() || !WeaponClass)
	{
		return;
	}

	// spawn the weapon
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.Instigator = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	Weapon = GetWorld()->SpawnActor<AShooterWeapon>(WeaponClass, GetActorTransform(), SpawnParams);
}

void AShooterNPC::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the death timer
	GetWorld()->GetTimerManager().ClearTimer(DeathTimer);
}

float AShooterNPC::TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	return ShooterCombat::ApplyDamage(*HealthComponent, Damage, EventInstigator, DamageCauser).AppliedDamage;
}

void AShooterNPC::AttachWeaponMeshes(AShooterWeapon* WeaponToAttach)
{
	const FAttachmentTransformRules AttachmentRule(EAttachmentRule::SnapToTarget, false);

	if (HasAuthority())
	{
		WeaponToAttach->AttachToActor(this, AttachmentRule);
	}

	// attach the weapon meshes
	WeaponToAttach->GetFirstPersonMesh()->AttachToComponent(GetFirstPersonMesh(), AttachmentRule, FirstPersonWeaponSocket);
	WeaponToAttach->GetThirdPersonMesh()->AttachToComponent(GetMesh(), AttachmentRule, ThirdPersonWeaponSocket);
}

void AShooterNPC::PlayFiringMontage(UAnimMontage* Montage)
{
	// unused
}

void AShooterNPC::AddWeaponRecoil(float Recoil)
{
	// unused
}

void AShooterNPC::OnWeaponAmmoChanged(AShooterWeapon* InWeapon)
{
	// unused
}

FVector AShooterNPC::GetWeaponTargetLocation()
{
	const bool bStandalone = IsNetMode(NM_Standalone);
	const FVector AimSource = bStandalone ? GetFirstPersonCameraComponent()->GetComponentLocation() : GetPawnViewLocation();

	FVector AimDir, AimTarget = FVector::ZeroVector;

	// do we have an aim target?
	if (CurrentAimTarget)
	{
		// target the actor location
		AimTarget = CurrentAimTarget->GetActorLocation();

		// apply a vertical offset to target head/feet
		AimTarget.Z += FMath::RandRange(MinAimOffsetZ, MaxAimOffsetZ);

		// get the aim direction and apply randomness in a cone
		AimDir = (AimTarget - AimSource).GetSafeNormal();
		AimDir = UKismetMathLibrary::RandomUnitVectorInConeInDegrees(AimDir, AimVarianceHalfAngle);

		
	} else {

		// no aim target, so just use the camera facing
		const FVector Forward = bStandalone ? GetFirstPersonCameraComponent()->GetForwardVector() : GetControlRotation().Vector();
		AimDir = UKismetMathLibrary::RandomUnitVectorInConeInDegrees(Forward, AimVarianceHalfAngle);

	}

	// calculate the unobstructed aim target location
	AimTarget = AimSource + (AimDir * AimRange);

	// run a visibility trace to see if there's obstructions
	FHitResult OutHit;

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	GetWorld()->LineTraceSingleByChannel(OutHit, AimSource, AimTarget, ECC_Visibility, QueryParams);

	// return either the impact point or the trace end
	return OutHit.bBlockingHit ? OutHit.ImpactPoint : OutHit.TraceEnd;
}

bool AShooterNPC::AddWeaponClass(const TSubclassOf<AShooterWeapon>& InWeaponClass)
{
	return false;
}

void AShooterNPC::OnWeaponActivated(AShooterWeapon* InWeapon)
{
	// unused
}

void AShooterNPC::OnWeaponDeactivated(AShooterWeapon* InWeapon)
{
	// unused
}

void AShooterNPC::OnSemiWeaponRefire()
{
	// are we still shooting?
	if (bIsShooting)
	{
		// fire the weapon
		Weapon->StartFiring();
	}
}

void AShooterNPC::HandleHealthChanged(float PreviousHealth, float CurrentHealth)
{
	CurrentHP = CurrentHealth;
}

void AShooterNPC::HandleDeath()
{
	// grant the death tag to the character
	Tags.AddUnique(DeathTag);

	// disable capsule collision
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// stop movement
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->StopActiveMovement();

	// enable ragdoll physics on the third person mesh
	GetMesh()->SetCollisionProfileName(RagdollCollisionProfile);
	GetMesh()->SetSimulatePhysics(true);
	GetMesh()->SetPhysicsBlendWeight(1.0f);

	if (HasAuthority())
	{
		StopShooting();
		if (IsValid(Weapon))
		{
			Weapon->DeactivateWeapon();
		}
		OnPawnDeath.Broadcast();

		if (AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>())
		{
			GameMode->RecordStandaloneDeath(EShooterCombatRole::Enemy);
		}

		if (DeferredDestructionTime > 0.0f)
		{
			GetWorldTimerManager().SetTimer(DeathTimer, this, &AShooterNPC::DeferredDestruction, DeferredDestructionTime);
		}
		else
		{
			DeathTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AShooterNPC::DeferredDestruction);
		}
	}
}

void AShooterNPC::DeferredDestruction()
{
	Destroy();
}

void AShooterNPC::StartShooting(AActor* ActorToShoot)
{
	if (!HasAuthority() || HealthComponent->IsDead() || !IsValid(Weapon) || !ShooterCombat::AreHostile(this, ActorToShoot))
	{
		return;
	}

	// save the aim target
	CurrentAimTarget = ActorToShoot;

	// raise the flag
	bIsShooting = true;

	// signal the weapon
	Weapon->StartFiring();
}

void AShooterNPC::StopShooting()
{
	// lower the flag
	bIsShooting = false;

	if (IsValid(Weapon))
	{
		Weapon->StopFiring();
	}
}
