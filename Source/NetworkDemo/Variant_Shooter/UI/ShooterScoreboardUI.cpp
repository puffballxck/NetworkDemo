#include "ShooterScoreboardUI.h"
#include "Components/TextBlock.h"
#include "ShooterGameState.h"
#include "ShooterPlayerState.h"

#define LOCTEXT_NAMESPACE "ShooterScoreboard"

void UShooterScoreboardUI::RefreshScoreboard(const AShooterGameState* GameState, const AShooterPlayerState* LocalState)
{
	// 使用本机已有的 PlayerArray，三列按相同顺序更新。
	TArray<const AShooterPlayerState*> Participants;
	if (GameState)
	{
		for (const APlayerState* State : GameState->PlayerArray)
		{
			const AShooterPlayerState* Participant = Cast<AShooterPlayerState>(State);
			if (IsValid(Participant) && Participant->IsMatchParticipant())
			{
				Participants.Add(Participant);
			}
		}
	}

	// 击杀降序、死亡升序，战绩相同则按名字排序。
	Participants.Sort([](const AShooterPlayerState& Left, const AShooterPlayerState& Right)
	{
		if (Left.GetKillCount() != Right.GetKillCount())
		{
			return Left.GetKillCount() > Right.GetKillCount();
		}
		if (Left.GetDeathCount() != Right.GetDeathCount())
		{
			return Left.GetDeathCount() < Right.GetDeathCount();
		}
		return Left.GetPlayerName() < Right.GetPlayerName();
	});

	TArray<FString> Names;
	TArray<FString> Kills;
	TArray<FString> Deaths;
	for (const AShooterPlayerState* Participant : Participants)
	{
		const FString Name = Participant->GetPlayerName().Replace(TEXT("\r"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "));
		Names.Add(Participant == LocalState ?
			FText::Format(LOCTEXT("LocalPlayerName", "{0} (You)"), FText::FromString(Name)).ToString() : Name);
		Kills.Add(FText::AsNumber(Participant->GetKillCount()).ToString());
		Deaths.Add(FText::AsNumber(Participant->GetDeathCount()).ToString());
	}

	if (PlayerNamesText)
	{
		PlayerNamesText->SetText(FText::FromString(FString::Join(Names, TEXT("\n"))));
	}
	if (KillsColumnText)
	{
		KillsColumnText->SetText(FText::FromString(FString::Join(Kills, TEXT("\n"))));
	}
	if (DeathsColumnText)
	{
		DeathsColumnText->SetText(FText::FromString(FString::Join(Deaths, TEXT("\n"))));
	}
}

#undef LOCTEXT_NAMESPACE
