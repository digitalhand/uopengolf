// SPDX-License-Identifier: MIT
#include "UI/Menu/RoundSetup.h"
#include "OpenGolfOnlineSubsystem.h"
#include "SOpenGolfQrSignIn.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/MenuStyle.h"
#include "UI/Menu/MainMenuInternal.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Text/STextBlock.h"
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

TSharedRef<SWidget> SRoundSetup::MakeProfileName(int32 Seat)
{
    const FOpenGolfRoundPlayer& Player = Setup.Players[Seat];
    const FString Id = Player.AccountId;
    const bool bNeedsSignIn = !Player.bAccount && Online->SeatNeedsSignIn(Id);
    // The field shows the name being typed, else the seat's saved name; it follows the roster without a rebuild.
    const auto Shown = [this, Id]
    {
        if (EditingProfileId == Id)
            return ProfileNameInput;
        const FOpenGolfRoundPlayer* Seated = Setup.Players.FindByPredicate([&Id](const FOpenGolfRoundPlayer& P) { return P.AccountId == Id; });
        return Seated ? Seated->Name : FString();
    };
    // One name at a time, never while it saves, and not for a guest who must sign in again first.
    const auto Locked = [this, Id, bNeedsSignIn]
    {
        return bNeedsSignIn || bSavingProfileName || (!EditingProfileId.IsEmpty() && EditingProfileId != Id);
    };
    const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
    // clang-format off
    // The name is the field, as on a local golfer's card: click it and type. Enter, or clicking away, saves it to the
    // golfer's profile; the menu's Escape puts the saved name back (CancelNameEdit). Enter keeps the focus, so a name
    // that cannot be saved can be fixed and sent again at once.
    Rows->AddSlot().AutoHeight()
    [
        SNew(SEditableText).Tag(ProfileNameTag(Seat)).HintText(FText::FromString(TEXT("Name")))
        .Justification(ETextJustify::Center).ColorAndOpacity(Style.TextColor).ClearKeyboardFocusOnCommit(false)
        .Font_Lambda([] { return HudStyle::Font("Bold", MenuStyle::BodySize); })
        .Text_Lambda([Shown] { return FText::FromString(Shown()); })
        .IsReadOnly_Lambda(Locked)
        .OnTextChanged_Lambda([this, Id, Shown, Locked](const FText& Value)
        {
            // Slate also reports the shown name changing by itself, such as a profile refresh: only typing edits it.
            if (Locked() || Value.ToString().Equals(Shown(), ESearchCase::CaseSensitive))
                return;
            EditingProfileId = Id;
            ProfileNameInput = Value.ToString();
            ProfileNameError.Reset();
        })
        .OnTextCommitted_Lambda([this, Id](const FText&, ETextCommit::Type How)
        {
            if (EditingProfileId != Id || bSavingProfileName)
                return;
            if (How == ETextCommit::OnCleared)
                CancelNameEdit();
            else if (How == ETextCommit::OnEnter || How == ETextCommit::OnUserMovedFocus)
                SaveProfileName();
        })
    ];
    Rows->AddSlot().AutoHeight()
    [
        SNew(STextBlock).AutoWrapText(true).Justification(ETextJustify::Center).ColorAndOpacity(Style.TextColor)
        .Font_Lambda([] { return HudStyle::Font("Regular", MenuStyle::HelpSize); })
        .Text_Lambda([this, Id]
        {
            const FString Help = EditingProfileId != Id ? FString() : bSavingProfileName ? FString(TEXT("Saving…")) : ProfileNameError;
            return FText::FromString(Help);
        })
        .Visibility_Lambda([this, Id]
        {
            return EditingProfileId == Id && (bSavingProfileName || !ProfileNameError.IsEmpty()) ? EVisibility::Visible : EVisibility::Collapsed;
        })
    ];
    // clang-format on
    if (bJoiningSeat && RejoiningId == Id)
    {
        Rows->AddSlot().AutoHeight()[MakeJoinControls()];
        return Rows;
    }
    if (bNeedsSignIn)
    {
        auto Button = MainMenuDetail::MakeButton(Style, FText::FromString(TEXT("Sign in again by QR")), [this, Id] { JoinByQr(Id); }, false, MenuStyle::NavSize);
        Button->SetEnabled(!bJoiningSeat);
        Rows->AddSlot().AutoHeight().Padding(0, 4, 0, 0)[Button];
    }
    return Rows;
}

bool SRoundSetup::CancelNameEdit()
{
    if (EditingProfileId.IsEmpty() || bSavingProfileName)
        return false;
    EditingProfileId.Reset();
    ProfileNameInput.Reset();
    ProfileNameError.Reset();
    return true;
}

void SRoundSetup::SaveProfileName()
{
    if (!Online.IsValid() || EditingProfileId.IsEmpty() || bSavingProfileName)
        return;
    const FOpenGolfRoundPlayer* Seated = Setup.Players.FindByPredicate([this](const FOpenGolfRoundPlayer& P) { return P.AccountId == EditingProfileId; });
    const FString Name = ProfileNameInput.TrimStartAndEnd();
    // An unchanged name, or a golfer who has left the group, just ends the edit.
    if (!Seated || Name.Equals(Seated->Name, ESearchCase::CaseSensitive))
    {
        CancelNameEdit();
        return;
    }
    if (Name.IsEmpty() || Name.Len() > MaxNameLength)
    {
        ProfileNameError = FString::Printf(TEXT("Enter a name between 1 and %d characters."), MaxNameLength);
        return;
    }
    const bool bHost = Seated->bAccount;
    bSavingProfileName = true;
    ProfileNameError.Reset();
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
            Page->ProfileNameError = TEXT("Could not save the name. Press Enter to try again.");
        Page->SyncGuestPlayers();
    };
    if (bHost)
        Online->UpdateDisplayName(Name, MoveTemp(Done));
    else
        Online->UpdateSeatDisplayName(EditingProfileId, Name, MoveTemp(Done));
}
