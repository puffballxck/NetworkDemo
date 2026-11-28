#include "Combat/ShooterCombat.h"
#include "Combat/HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "ShooterGameMode.h"
#include "Weapons/ShooterProjectile.h"

namespace
{
bool IsHostileSource(const FShooterDamageSource& Source, const AActor* Target)
{
	const EShooterCombatRole TargetRole = ShooterCombat::GetRole(Target);
	if (Source.Role == EShooterCombatRole::None || TargetRole == EShooterCombatRole::None || Source.Attacker.Get() == Target)
	{
		return false;
	}

	// 旧 Pawn 发出的投射物也不能打伤同一玩家的新 Pawn。
	if (const APawn* TargetPawn = Cast<APawn>(Target))
	{
		if ((Source.Controller.IsValid() && Source.Controller.Get() == TargetPawn->GetController()) ||
			(Source.PlayerState.IsValid() && Source.PlayerState.Get() == TargetPawn->GetPlayerState()))
		{
			return false;
		}
	}

	// 两个不同的玩家互为敌人，Enemy 和 Monster 共享阵营。
	return Source.Role == EShooterCombatRole::Player || TargetRole == EShooterCombatRole::Player;
}
}

EShooterCombatRole ShooterCombat::GetRole(const AActor* Actor)
{
	if (IsValid(Actor) && Actor->Implements<UShooterCombatant>())
	{
		return IShooterCombatant::Execute_GetCombatRole(Actor);
	}

	return EShooterCombatRole::None;
}

FShooterDamageSource ShooterCombat::CaptureSource(AActor* Attacker, AController* Controller, AActor* DamageCauser)
{
	const APawn* Pawn = Cast<APawn>(Attacker);
	if (!Controller && Pawn)
	{
		Controller = Pawn->GetController();
	}

	FShooterDamageSource Source;
	Source.Role = GetRole(Attacker);
	Source.Attacker = Attacker;
	Source.Controller = Controller;
	Source.PlayerState = Controller ? Controller->GetPlayerState<APlayerState>() : (Pawn ? Pawn->GetPlayerState() : nullptr);
	Source.DamageCauser = DamageCauser;
	return Source;
}

bool ShooterCombat::AreHostile(AActor* Attacker, const AActor* Target)
{
	return IsHostileSource(CaptureSource(Attacker, nullptr, nullptr), Target);
}

bool ShooterCombat::IsCombatActive(const UWorld* World)
{
	const AShooterGameMode* GameMode = World ? World->GetAuthGameMode<AShooterGameMode>() : nullptr;
	return GameMode && GameMode->IsMatchInProgress();
}

FShooterDamageResult ShooterCombat::ApplyDamage(UHealthComponent& Health, float Amount, AController* Instigator, AActor* Causer)
{
	AActor* Target = Health.GetOwner();
	if (!IsValid(Target) || !Target->HasAuthority() || !Target->CanBeDamaged() || !IsCombatActive(Target->GetWorld()))
	{
		return {};
	}

	if (const AShooterProjectile* Projectile = Cast<AShooterProjectile>(Causer))
	{
		const FShooterDamageSource& Source = Projectile->GetDamageSource();
		return IsHostileSource(Source, Target) ? Health.ApplyDamage(Amount, Source) : FShooterDamageResult{};
	}

	AActor* Attacker = IsValid(Instigator) ? Instigator->GetPawn() : nullptr;
	if (!Attacker && IsValid(Causer))
	{
		Attacker = GetRole(Causer) != EShooterCombatRole::None ? Causer : Causer->GetInstigator();
	}

	const FShooterDamageSource Source = CaptureSource(Attacker, Instigator, Causer);
	return IsHostileSource(Source, Target) ? Health.ApplyDamage(Amount, Source) : FShooterDamageResult{};
}
