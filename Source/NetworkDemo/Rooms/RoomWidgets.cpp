#include "RoomWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "RoomPlayerControllers.h"
#include "RoomSubsystem.h"

#define LOCTEXT_NAMESPACE "NetworkDemoRoomWidgets"

namespace
{
	UVerticalBox* BuildPanel(UWidgetTree& Tree)
	{
		UOverlay* Root = Tree.ConstructWidget<UOverlay>();
		Tree.RootWidget = Root;
		UBorder* Background = Tree.ConstructWidget<UBorder>();
		Background->SetBrushColor(FLinearColor(0.015f, 0.023f, 0.034f));
		UOverlaySlot* BackgroundSlot = Root->AddChildToOverlay(Background);
		BackgroundSlot->SetHorizontalAlignment(HAlign_Fill);
		BackgroundSlot->SetVerticalAlignment(VAlign_Fill);

		USizeBox* Width = Tree.ConstructWidget<USizeBox>();
		Width->SetWidthOverride(480.0f);
		UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Width);
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
		UBorder* Panel = Tree.ConstructWidget<UBorder>();
		Panel->SetBrushColor(FLinearColor(0.048f, 0.064f, 0.085f));
		Panel->SetPadding(FMargin(24.0f));
		Width->SetContent(Panel);
		UVerticalBox* Body = Tree.ConstructWidget<UVerticalBox>();
		Panel->SetContent(Body);
		return Body;
	}

	UTextBlock* MakeText(UWidgetTree& Tree, const FText& Text, int32 Size, FLinearColor Color = FLinearColor::White)
	{
		UTextBlock* Label = Tree.ConstructWidget<UTextBlock>();
		FSlateFontInfo Font = Label->GetFont();
		Font.Size = Size;
		Label->SetFont(Font);
		Label->SetText(Text);
		Label->SetColorAndOpacity(FSlateColor(Color));
		return Label;
	}

	void AddRow(UVerticalBox& Panel, UWidget* Widget)
	{
		Panel.AddChildToVerticalBox(Widget)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	UButton* AddButton(UWidgetTree& Tree, UVerticalBox& Panel, UTextBlock* Label)
	{
		UButton* Button = Tree.ConstructWidget<UButton>();
		Button->SetContent(Label);
		AddRow(Panel, Button);
		return Button;
	}
}

TSharedRef<SWidget> UMainMenuWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		UVerticalBox& Panel = *BuildPanel(*WidgetTree);
		AddRow(Panel, MakeText(*WidgetTree, LOCTEXT("MainTitle", "NetworkDemo"), 30));
		AddRow(Panel, MakeText(*WidgetTree, LOCTEXT("ServerAddress", "服务器地址"), 16));
		Address = WidgetTree->ConstructWidget<UEditableTextBox>();
		Address->SetText(FText::FromString(TEXT("127.0.0.1:7777")));
		AddRow(Panel, Address);
		CreateButton = AddButton(*WidgetTree, Panel, MakeText(*WidgetTree, LOCTEXT("Create", "创建房间"), 17));
		JoinButton = AddButton(*WidgetTree, Panel, MakeText(*WidgetTree, LOCTEXT("Join", "加入房间"), 17));
		CreateButton->OnClicked.AddDynamic(this, &UMainMenuWidget::CreateRoom);
		JoinButton->OnClicked.AddDynamic(this, &UMainMenuWidget::JoinRoom);
		Status = MakeText(*WidgetTree, FText::GetEmpty(), 15);
		Status->SetAutoWrapText(true);
		AddRow(Panel, Status);
	}
	return Super::RebuildWidget();
}

void UMainMenuWidget::SetConnectionStatus(const FText& Message, bool bConnecting)
{
	Status->SetText(Message);
	Status->SetColorAndOpacity(FSlateColor(bConnecting ? FLinearColor::White : FLinearColor(1.0f, 0.53f, 0.42f)));
	Address->SetIsEnabled(!bConnecting);
	CreateButton->SetIsEnabled(!bConnecting);
	JoinButton->SetIsEnabled(!bConnecting);
}

void UMainMenuWidget::CreateRoom()
{
	Connect(true);
}

void UMainMenuWidget::JoinRoom()
{
	Connect(false);
}

void UMainMenuWidget::Connect(bool bCreate)
{
	if (AMainMenuPlayerController* Player = GetOwningPlayer<AMainMenuPlayerController>())
	{
		Player->ConnectToRoom(Address->GetText().ToString(), bCreate);
	}
}

TSharedRef<SWidget> ULobbyWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		UVerticalBox& Panel = *BuildPanel(*WidgetTree);
		Title = MakeText(*WidgetTree, LOCTEXT("LobbyTitle", "房间"), 28);
		Count = MakeText(*WidgetTree, FText::GetEmpty(), 16);
		AddRow(Panel, Title);
		AddRow(Panel, Count);

		USizeBox* ListSize = WidgetTree->ConstructWidget<USizeBox>();
		ListSize->SetHeightOverride(240.0f);
		UScrollBox* List = WidgetTree->ConstructWidget<UScrollBox>();
		Players = WidgetTree->ConstructWidget<UVerticalBox>();
		List->AddChild(Players);
		ListSize->SetContent(List);
		AddRow(Panel, ListSize);

		Status = MakeText(*WidgetTree, LOCTEXT("LoadingRoom", "正在同步房间信息…"), 15);
		AddRow(Panel, Status);
		Error = MakeText(*WidgetTree, FText::GetEmpty(), 15, FLinearColor(1.0f, 0.53f, 0.42f));
		Error->SetAutoWrapText(true);
		Error->SetVisibility(ESlateVisibility::Collapsed);
		AddRow(Panel, Error);
		ActionLabel = MakeText(*WidgetTree, LOCTEXT("Ready", "准备"), 17);
		ActionButton = AddButton(*WidgetTree, Panel, ActionLabel);
		ActionButton->SetIsEnabled(false);
		ActionButton->OnClicked.AddDynamic(this, &ULobbyWidget::OnAction);
		UButton* LeaveButton = AddButton(*WidgetTree, Panel, MakeText(*WidgetTree, LOCTEXT("Exit", "退出房间"), 17));
		LeaveButton->OnClicked.AddDynamic(this, &ULobbyWidget::LeaveRoom);
	}
	return Super::RebuildWidget();
}

void ULobbyWidget::SetRoom(const FRoomState& Room, int32 LocalId)
{
	if (Room.Members.IsEmpty())
	{
		return;
	}

	Title->SetText(FText::FromString(Room.Name));
	Count->SetText(FText::Format(LOCTEXT("MemberCount", "玩家  {0} / {1}"), Room.Members.Num(), FRoomState::MaxPlayers));
	Players->ClearChildren();
	const int32 HostId = Room.GetHostId();
	const FRoomMember* LocalMember = nullptr;
	for (const FRoomMember& Member : Room.Members)
	{
		const bool bIsLocal = Member.PlayerId == LocalId;
		if (bIsLocal)
		{
			LocalMember = &Member;
		}
		const FText Role = Member.PlayerId == HostId ? LOCTEXT("Host", "房主") :
			(Member.bReady ? LOCTEXT("IsReady", "已准备") : LOCTEXT("NotReady", "未准备"));
		const FText Line = FText::Format(LOCTEXT("PlayerRow", "{0}{1}    {2}"), FText::FromString(Member.Name),
			bIsLocal ? LOCTEXT("LocalMarker", "（你）") : FText::GetEmpty(), Role);
		AddRow(*Players, MakeText(*WidgetTree, Line, 16));
	}

	bLocalIsHost = LocalId == HostId;
	bLocalReady = LocalMember && LocalMember->bReady;
	ActionLabel->SetText(bLocalIsHost ? LOCTEXT("Start", "开始比赛") :
		(bLocalReady ? LOCTEXT("CancelReady", "取消准备") : LOCTEXT("Ready", "准备")));
	const bool bEnoughPlayers = Room.Members.Num() >= FRoomState::MinPlayers;
	const bool bAllReady = Room.AreGuestsReady();
	ActionButton->SetIsEnabled(LocalMember && !Room.bRoundActive && (!bLocalIsHost || (bEnoughPlayers && bAllReady)));

	FText Hint;
	if (Room.bRoundActive)
	{
		Hint = LOCTEXT("LoadingBattle", "正在加载战斗地图…");
	}
	else if (!bEnoughPlayers)
	{
		Hint = LOCTEXT("NeedPlayers", "至少需要 2 名玩家才能开始。");
	}
	else if (!bAllReady)
	{
		Hint = LOCTEXT("WaitReady", "等待所有房客准备。");
	}
	else if (!bLocalIsHost)
	{
		Hint = LOCTEXT("WaitHost", "等待房主开始比赛。");
	}
	Status->SetText(Hint);
	SetRoomError(FText::GetEmpty());
}

void ULobbyWidget::SetRoomError(const FText& Message)
{
	Error->SetText(Message);
	Error->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
}

void ULobbyWidget::OnAction()
{
	if (ALobbyPlayerController* Player = GetOwningPlayer<ALobbyPlayerController>())
	{
		if (bLocalIsHost)
		{
			Player->ServerStartRound();
		}
		else
		{
			Player->ServerSetReady(!bLocalReady);
		}
	}
}

void ULobbyWidget::LeaveRoom()
{
	if (ALobbyPlayerController* Player = GetOwningPlayer<ALobbyPlayerController>())
	{
		Player->LeaveRoom();
	}
}

#undef LOCTEXT_NAMESPACE
