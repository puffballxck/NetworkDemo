#pragma once

#include "Blueprint/UserWidget.h"
#include "RoomWidgets.generated.h"

struct FRoomState;
class UButton;
class UEditableTextBox;
class UTextBlock;
class UVerticalBox;

UCLASS()
class UMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetConnectionStatus(const FText& Message, bool bConnecting);
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> Address;
	UPROPERTY(Transient)
	TObjectPtr<UButton> CreateButton;
	UPROPERTY(Transient)
	TObjectPtr<UButton> JoinButton;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Status;

	UFUNCTION()
	void CreateRoom();
	UFUNCTION()
	void JoinRoom();
	void Connect(bool bCreate);
};

UCLASS()
class ULobbyWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetRoom(const FRoomState& Room, int32 LocalId);
	void SetRoomError(const FText& Message);
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Title;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Count;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Players;
	UPROPERTY(Transient)
	TObjectPtr<UButton> ActionButton;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ActionLabel;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Status;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Error;

	bool bLocalIsHost = false;
	bool bLocalReady = false;

	UFUNCTION()
	void OnAction();
	UFUNCTION()
	void LeaveRoom();
};
