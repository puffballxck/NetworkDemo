#include "Combat/HealthComponent.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UHealthComponent::UHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
	SetIsReplicatedByDefault(true);
}

void UHealthComponent::InitializeComponent()
{
	Super::InitializeComponent();

	if (GetOwner()->HasAuthority())
	{
		HealthState.Maximum = FMath::IsFinite(DefaultMaxHealth) ? FMath::Max(1.0f, DefaultMaxHealth) : 100.0f;
		HealthState.Current = HealthState.Maximum;
	}
}

void UHealthComponent::ResetForRespawn()
{
	// 伤害委托是同步的，等这一轮伤害结算结束才能开始新的生命。
	if (GetOwner()->HasAuthority() && !bProcessingHealthChange)
	{
		const FShooterHealthState PreviousState = HealthState;
		HealthState.Current = HealthState.Maximum;
		LastDamageResult = {};
		// 走既有血量变化通知，重置血量不会触发伤害结算或吸血。
		OnRep_HealthState(PreviousState);
	}
}

void UHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UHealthComponent, HealthState);
}

FShooterDamageResult UHealthComponent::ApplyDamage(float Amount, const FShooterDamageSource& Source)
{
	FShooterDamageResult Result;
	Result.HealthBefore = HealthState.Current;
	Result.HealthAfter = HealthState.Current;
	Result.Victim = GetOwner();
	Result.Source = Source;

	if (!GetOwner()->HasAuthority() || bProcessingHealthChange || IsDead() || !FMath::IsFinite(Amount) || Amount <= 0.0f)
	{
		return Result;
	}

	const FShooterHealthState PreviousState = HealthState;
	Result.HealthAfter = FMath::Max(0.0f, HealthState.Current - Amount);
	Result.AppliedDamage = Result.HealthBefore - Result.HealthAfter;
	if (Result.AppliedDamage <= 0.0f)
	{
		return Result;
	}

	TGuardValue<bool> Guard(bProcessingHealthChange, true);
	HealthState.Current = Result.HealthAfter;
	Result.bKilled = IsDead();
	LastDamageResult = Result;

	OnDamageResolved.Broadcast(Result);
	OnRep_HealthState(PreviousState);
	return Result;
}

float UHealthComponent::Heal(float Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bProcessingHealthChange || IsDead() ||
		!FMath::IsFinite(Amount) || Amount <= 0.0f)
	{
		return 0.0f;
	}

	TGuardValue<bool> Guard(bProcessingHealthChange, true);
	const FShooterHealthState PreviousState = HealthState;
	HealthState.Current = FMath::Min(HealthState.Current + Amount, HealthState.Maximum);
	OnRep_HealthState(PreviousState);
	return HealthState.Current - PreviousState.Current;
}

void UHealthComponent::OnRep_HealthState(FShooterHealthState PreviousState)
{
	if (PreviousState.Current != HealthState.Current || PreviousState.Maximum != HealthState.Maximum)
	{
		OnHealthChanged.Broadcast(PreviousState.Current, HealthState.Current);
	}

	if (PreviousState.Current > 0.0f && IsDead())
	{
		OnDeath.Broadcast();
	}
}
