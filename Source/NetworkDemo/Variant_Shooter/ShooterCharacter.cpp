// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterCharacter.h"
#include "Combat/HealthComponent.h"
#include "ShooterWeapon.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "Components/InputComponent.h"
#include "Components/PawnNoiseEmitterComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "ShooterGameMode.h"

AShooterCharacter::AShooterCharacter()
{
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
	HealthComponent->DefaultMaxHealth = 500.0f;

	// create the noise emitter component
	PawnNoiseEmitter = CreateDefaultSubobject<UPawnNoiseEmitterComponent>(TEXT("Pawn Noise Emitter"));

	// configure movement
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 600.0f, 0.0f);
}

void AShooterCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AShooterCharacter, CurrentWeapon);
}

void AShooterCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	HealthComponent->OnDeath.AddUniqueDynamic(this, &AShooterCharacter::HandleDeath);
}

void AShooterCharacter::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the respawn timer
	GetWorld()->GetTimerManager().ClearTimer(RespawnTimer);
}

void AShooterCharacter::UnPossessed()
{
	if (HasAuthority() && IsValid(CurrentWeapon))
	{
		CurrentWeapon->StopFiring();
	}

	Super::UnPossessed();
}

void AShooterCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// base class handles move, aim and jump inputs
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		// Firing
		EnhancedInputComponent->BindAction(FireAction, ETriggerEvent::Started, this, &AShooterCharacter::DoStartFiring);
		EnhancedInputComponent->BindAction(FireAction, ETriggerEvent::Completed, this, &AShooterCharacter::DoStopFiring);
		EnhancedInputComponent->BindAction(FireAction, ETriggerEvent::Canceled, this, &AShooterCharacter::DoStopFiring);

		// Switch weapon
		EnhancedInputComponent->BindAction(SwitchWeaponAction, ETriggerEvent::Started, this, &AShooterCharacter::DoSwitchWeapon);
	}

}

float AShooterCharacter::TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	return ShooterCombat::ApplyDamage(*HealthComponent, Damage, EventInstigator, DamageCauser).AppliedDamage;
}

void AShooterCharacter::DoAim(float Yaw, float Pitch)
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoAim(Yaw, Pitch);
	}
}

void AShooterCharacter::DoMove(float Right, float Forward)
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoMove(Right, Forward);
	}
}

void AShooterCharacter::DoJumpStart()
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoJumpStart();
	}
}

void AShooterCharacter::DoJumpEnd()
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoJumpEnd();
	}
}

void AShooterCharacter::DoStartFiring()
{
	if (IsLocallyControlled() && !IsDead())
	{
		ServerStartFiring();
	}
}

void AShooterCharacter::DoStopFiring()
{
	if (IsLocallyControlled())
	{
		ServerStopFiring();
	}
}

void AShooterCharacter::ServerStartFiring_Implementation()
{
	if (GetController() && !IsDead() && IsValid(CurrentWeapon))
	{
		CurrentWeapon->StartFiring();
	}
}

void AShooterCharacter::ServerStopFiring_Implementation()
{
	if (IsValid(CurrentWeapon))
	{
		CurrentWeapon->StopFiring();
	}
}

void AShooterCharacter::DoSwitchWeapon()
{
	if (IsLocallyControlled() && !IsDead())
	{
		ServerSwitchWeapon();
	}
}

void AShooterCharacter::ServerSwitchWeapon_Implementation()
{
	if (!GetController() || IsDead())
	{
		return;
	}

	OwnedWeapons.RemoveAll([](const TObjectPtr<AShooterWeapon>& Weapon) { return !IsValid(Weapon); });
	if (OwnedWeapons.Num() > 1)
	{
		const int32 NextIndex = (OwnedWeapons.Find(CurrentWeapon) + 1) % OwnedWeapons.Num();
		EquipWeapon(OwnedWeapons[NextIndex]);
	}
}

void AShooterCharacter::EquipWeapon(AShooterWeapon* Weapon)
{
	if (IsValid(CurrentWeapon))
	{
		CurrentWeapon->DeactivateWeapon();
	}

	CurrentWeapon = Weapon;
	CurrentWeapon->ActivateWeapon(PlayerTag);
}

void AShooterCharacter::AttachWeaponMeshes(AShooterWeapon* Weapon)
{
	const FAttachmentTransformRules AttachmentRule(EAttachmentRule::SnapToTarget, false);

	// 根组件由服务器复制；两个武器网格在各端挂到各自的角色插槽。
	if (HasAuthority())
	{
		Weapon->AttachToActor(this, AttachmentRule);
	}

	// attach the weapon meshes
	Weapon->GetFirstPersonMesh()->AttachToComponent(GetFirstPersonMesh(), AttachmentRule, FirstPersonWeaponSocket);
	Weapon->GetThirdPersonMesh()->AttachToComponent(GetMesh(), AttachmentRule, ThirdPersonWeaponSocket);
	
}

void AShooterCharacter::PlayFiringMontage(UAnimMontage* Montage)
{
	if (IsLocallyControlled() && Montage)
	{
		if (UAnimInstance* AnimInstance = GetFirstPersonMesh()->GetAnimInstance())
		{
			AnimInstance->Montage_Play(Montage);
		}
	}
}

void AShooterCharacter::AddWeaponRecoil(float Recoil)
{
	// apply the recoil as pitch input
	AddControllerPitchInput(Recoil);
}

void AShooterCharacter::OnWeaponAmmoChanged(AShooterWeapon* Weapon)
{
	if (Weapon == CurrentWeapon)
	{
		RefreshWeaponHUD();
	}
}

FVector AShooterCharacter::GetWeaponTargetLocation()
{
	// 使用服务器已有的眼睛位置和控制旋转，适用于无渲染的 Dedicated Server。
	const bool bStandalone = IsNetMode(NM_Standalone);
	const FVector Start = bStandalone ? GetFirstPersonCameraComponent()->GetComponentLocation() : GetPawnViewLocation();
	const FVector AimDirection = bStandalone ? GetFirstPersonCameraComponent()->GetForwardVector() : GetControlRotation().Vector();
	const FVector End = Start + AimDirection * MaxAimDistance;

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	FHitResult OutHit;
	GetWorld()->LineTraceSingleByChannel(OutHit, Start, End, ECC_Visibility, QueryParams);

	return OutHit.bBlockingHit ? OutHit.ImpactPoint : End;
}

bool AShooterCharacter::AddWeaponClass(const TSubclassOf<AShooterWeapon>& WeaponClass)
{
	if (!HasAuthority() || IsDead() || !WeaponClass || FindWeaponOfType(WeaponClass))
	{
		return false;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.Instigator = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::MultiplyWithRoot;

	AShooterWeapon* AddedWeapon = GetWorld()->SpawnActor<AShooterWeapon>(WeaponClass, GetActorTransform(), SpawnParams);
	if (!IsValid(AddedWeapon))
	{
		return false;
	}

	OwnedWeapons.Add(AddedWeapon);
	EquipWeapon(AddedWeapon);
	return true;
}

void AShooterCharacter::OnWeaponActivated(AShooterWeapon* Weapon)
{
	OnRep_CurrentWeapon();
}

void AShooterCharacter::OnRep_CurrentWeapon()
{
	if (IsValid(CurrentWeapon) && !IsDead())
	{
		GetFirstPersonMesh()->SetAnimInstanceClass(CurrentWeapon->GetFirstPersonAnimInstanceClass());
		GetMesh()->SetAnimInstanceClass(CurrentWeapon->GetThirdPersonAnimInstanceClass());
	}

	RefreshWeaponHUD();
}

void AShooterCharacter::RefreshWeaponHUD()
{
	int32 MagazineSize;
	int32 Bullets;
	GetWeaponAmmo(MagazineSize, Bullets);
	OnBulletCountUpdated.Broadcast(MagazineSize, Bullets);
}

void AShooterCharacter::GetWeaponAmmo(int32& OutMagazineSize, int32& OutBullets) const
{
	const bool bHasWeapon = !IsDead() && IsValid(CurrentWeapon);
	OutMagazineSize = bHasWeapon ? CurrentWeapon->GetMagazineSize() : 0;
	OutBullets = bHasWeapon ? CurrentWeapon->GetBulletCount() : 0;
}

void AShooterCharacter::OnWeaponDeactivated(AShooterWeapon* Weapon)
{
	// unused
}

void AShooterCharacter::OnSemiWeaponRefire()
{
	// unused
}

AShooterWeapon* AShooterCharacter::FindWeaponOfType(TSubclassOf<AShooterWeapon> WeaponClass) const
{
	// check each owned weapon
	for (AShooterWeapon* Weapon : OwnedWeapons)
	{
		if (IsValid(Weapon) && Weapon->IsA(WeaponClass))
		{
			return Weapon;
		}
	}

	// weapon not found
	return nullptr;

}

void AShooterCharacter::HandleDeath()
{
	if (HasAuthority())
	{
		if (IsValid(CurrentWeapon))
		{
			CurrentWeapon->DeactivateWeapon();
		}
		CurrentWeapon = nullptr;

		if (AShooterGameMode* GameMode = GetWorld()->GetAuthGameMode<AShooterGameMode>())
		{
			GameMode->RecordStandaloneDeath(EShooterCombatRole::Player);
		}

		// 延迟为零时也等伤害调用结束，再销毁当前 Pawn。
		if (RespawnTime > 0.0f)
		{
			GetWorldTimerManager().SetTimer(RespawnTimer, this, &AShooterCharacter::OnRespawn, RespawnTime);
		}
		else
		{
			RespawnTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AShooterCharacter::OnRespawn);
		}
	}

	Tags.AddUnique(DeathTag);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	RefreshWeaponHUD();
	BP_OnDeath();
}

void AShooterCharacter::OnRespawn()
{
	AController* RespawningController = GetController();
	AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
	if (Destroy() && IsValid(GameMode) && IsValid(RespawningController))
	{
		GameMode->RestartPlayer(RespawningController);
	}
}

bool AShooterCharacter::IsDead() const
{
	return HealthComponent->IsDead();
}
