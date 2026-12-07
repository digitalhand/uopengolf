// SPDX-License-Identifier: MIT
#include "UI/Menu/RoundSetup.h"
#include "OpenGolfOnlineSubsystem.h"
#include "SOpenGolfQrSignIn.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/MenuStyle.h"
#include "UI/Menu/MainMenuInternal.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"

using namespace OpenGolfPlay;
using MainMenuDetail::MakeText;

void SRoundSetup::SyncGuestPlayers()
{
    const auto Guests = Online->GetSeatPlayers();
    Setup.Players.RemoveAll([&Guests](const FOpenGolfRoundPlayer& Player)
    {
        return !Player.bAccount && !Player.AccountId.IsEmpty() &&
            !Guests.ContainsByPredicate([&Player](const FOpenGolfSeatPlayer& Guest) { return Guest.Id == Player.AccountId; });
    });
    // A group of four QR guests has already used every seat, including the one normally offered to the host.
    if (Guests.Num() == MaxPlayers)
        Setup.Players.RemoveAll([](const FOpenGolfRoundPlayer& Player) { return Player.bAccount; });
    for (const FOpenGolfSeatPlayer& Guest : Guests)
    {
        auto* Player = Setup.Players.FindByPredicate([&Guest](const FOpenGolfRoundPlayer& P) { return P.AccountId == Guest.Id; });
        if (!Player && Setup.Players.Num() < MaxPlayers)
            Player = &Setup.Players.AddDefaulted_GetRef();
        if (Player && !Player->bAccount)
        {
            Player->AccountId = Guest.Id;
            Player->Name = Guest.Name.Left(MaxNameLength);
            Player->PictureUrl = Guest.PictureUrl;
        }
    }
    if (!Setup.Players.ContainsByPredicate([this](const FOpenGolfRoundPlayer& Player) { return Player.AccountId == EditingProfileId; }))
    {
        EditingProfileId.Reset();
        ProfileNameInput.Reset();
        ProfileNameError.Reset();
        bSavingProfileName = false;
    }
    RefreshPlayers();
}

void SRoundSetup::SyncHostProfile()
{
    auto* Host = Setup.Players.FindByPredicate([](const FOpenGolfRoundPlayer& P) { return P.bAccount; });
    if (!Host || !Online.IsValid())
        return;
    FString Id;
    if (Online->HasSession() && Online->GetProfile())
        Online->GetProfile()->TryGetStringField(TEXT("id"), Id);
    const FString Name = Online->GetDisplayName();
    Host->AccountId = Id;
    Host->Name = Name.IsEmpty() ? TEXT("Guest") : Name.Left(MaxNameLength);
    SyncGuestPlayers();
}

void SRoundSetup::JoinByQr(const FString& ExpectedId)
{
    if (!Online.IsValid() || bJoiningSeat)
        return;
    bJoiningSeat = true;
    RejoiningId = ExpectedId;
    const TWeakPtr<SRoundSetup> Weak = SharedThis(this);
    Online->BeginSeatJoin([Weak](const FOpenGolfSeatPlayer&)
    {
        if (const auto Page = Weak.Pin())
        {
            Page->bJoiningSeat = false;
            Page->RejoiningId.Reset();
            Page->ProfileNameError.Reset();
        }
    }, ExpectedId);
    RefreshPlayers();
}

TSharedRef<SWidget> SRoundSetup::MakeJoinControls()
{
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [SNew(SOpenGolfQrSignIn).Online(Online.Get()).Style(Style).Size(160)]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Style.TextColor)
            .Text_Lambda([this] { return FText::FromString(Online.IsValid() ? Online->GetSeatJoinError() : FString()); })
            .Visibility_Lambda([this] { return Online.IsValid() && !Online->GetSeatJoinError().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
        [
            SNew(SButton).ButtonStyle(&Style.Button).HAlign(HAlign_Center)
            .OnClicked_Lambda([this]
            {
                if (Online.IsValid()) Online->EndSeatJoin();
                bJoiningSeat = false;
                RejoiningId.Reset();
                RefreshPlayers();
                return FReply::Handled();
            })
            [MakeText(FText::FromString(TEXT("Cancel join")), MenuStyle::NavSize)]
        ];
}

TSharedRef<SWidget> SRoundSetup::MakeProfileName(const FOpenGolfRoundPlayer& Player)
{
    const FString Id = Player.AccountId;
    const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
    Rows->AddSlot().AutoHeight().HAlign(HAlign_Center)[MakeText(FText::FromString(Player.Name), MenuStyle::BodySize)];
    if (bJoiningSeat && RejoiningId == Id)
    {
        Rows->AddSlot().AutoHeight()[MakeJoinControls()];
        return Rows;
    }
    const auto AddButton = [this, &Rows](const TCHAR* Label, TFunction<void()> Click, bool bEnabled)
    {
        auto Button = MainMenuDetail::MakeButton(Style, FText::FromString(Label), MoveTemp(Click), false, MenuStyle::NavSize);
        Button->SetEnabled(bEnabled);
        Rows->AddSlot().AutoHeight().Padding(0, 4, 0, 0)[Button];
    };
    const bool bNeedsSignIn = !Player.bAccount && Online->SeatNeedsSignIn(Id);
    if (EditingProfileId == Id)
    {
        Rows->AddSlot().AutoHeight().Padding(0, 4, 0, 0)
        [
            SNew(SEditableTextBox).Style(&Style.TextField.GetValue()).Text(FText::FromString(ProfileNameInput))
            .HintText(FText::FromString(TEXT("Display name"))).IsEnabled(!bSavingProfileName)
            .OnTextChanged_Lambda([this](const FText& Value) { ProfileNameInput = Value.ToString(); })
            .OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How) { if (How == ETextCommit::OnEnter) SaveProfileName(); })
        ];
        if (!ProfileNameError.IsEmpty())
            Rows->AddSlot().AutoHeight()[MakeText(FText::FromString(ProfileNameError), MenuStyle::HelpSize)];
        if (!bNeedsSignIn)
            AddButton(bSavingProfileName ? TEXT("Saving…") : TEXT("Save name"), [this] { SaveProfileName(); }, !bSavingProfileName);
        AddButton(TEXT("Cancel"), [this]
        {
            EditingProfileId.Reset();
            ProfileNameInput.Reset();
            ProfileNameError.Reset();
            RefreshPlayers();
        }, !bSavingProfileName);
    }
    else if (!bNeedsSignIn)
    {
        AddButton(TEXT("Edit name"), [this, Id, Name = Player.Name]
        {
            EditingProfileId = Id;
            ProfileNameInput = Name;
            ProfileNameError.Reset();
            RefreshPlayers();
        }, EditingProfileId.IsEmpty());
    }
    if (bNeedsSignIn)
        AddButton(TEXT("Sign in again by QR"), [this, Id] { JoinByQr(Id); }, !bJoiningSeat);
    return Rows;
}

void SRoundSetup::SaveProfileName()
{
    if (!Online.IsValid() || EditingProfileId.IsEmpty() || bSavingProfileName)
        return;
    const FString Name = ProfileNameInput.TrimStartAndEnd();
    if (Name.IsEmpty() || Name.Len() > MaxNameLength)
    {
        ProfileNameError = FString::Printf(TEXT("Enter a name between 1 and %d characters."), MaxNameLength);
        RefreshPlayers();
        return;
    }
    bSavingProfileName = true;
    ProfileNameError.Reset();
    RefreshPlayers();
    const TWeakPtr<SRoundSetup> Weak = SharedThis(this);
    auto Done = [Weak, Id = EditingProfileId](bool bSaved)
    {
        const auto Page = Weak.Pin();
        if (!Page || Page->EditingProfileId != Id)
            return;
        Page->bSavingProfileName = false;
        if (bSaved)
        {
            Page->EditingProfileId.Reset();
            Page->ProfileNameInput.Reset();
        }
        else
            Page->ProfileNameError = TEXT("Could not save your name. Try again.");
        Page->SyncGuestPlayers();
    };
    const bool bHost = Setup.Players.ContainsByPredicate([this](const FOpenGolfRoundPlayer& Player)
    {
        return Player.bAccount && Player.AccountId == EditingProfileId;
    });
    if (bHost)
        Online->UpdateDisplayName(Name, MoveTemp(Done));
    else
        Online->UpdateSeatDisplayName(EditingProfileId, Name, MoveTemp(Done));
}
