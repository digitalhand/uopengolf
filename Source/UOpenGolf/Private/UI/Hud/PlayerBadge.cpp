// SPDX-License-Identifier: MIT
#include "UI/Hud/PlayerBadge.h"
#include "OpenGolfOnlineSubsystem.h"
#include "OpenGolfSettings.h"
#include "Profile/AvatarCatalog.h"
#include "UI/Common/AvatarImage.h"
#include "UI/Common/HudStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace PlayerBadgeDetail
{
    /** From the club button's label, which has its own right padding. */
    constexpr float LeftGap = 6.0f;
    constexpr float NameGap = 8.0f;
    /** To the toolbar tile's edge, as the club button leaves after its label. */
    constexpr float RightGap = 12.0f;
    /** The initial on a disc without a picture. */
    constexpr int32 InitialSize = 16;
} // namespace PlayerBadgeDetail

void SPlayerBadge::Construct(const FArguments& Args)
{
    using namespace PlayerBadgeDetail;
    Online = Args._Online;
    Name = Args._Name;
    Texture = Args._Texture;
    SetTag(TEXT("PlayerBadge"));
    const TSharedRef<SAvatarImage> Avatar = SNew(SAvatarImage).Tag(TEXT("PlayerBadgeAvatar")).Size(AvatarSize)
        .Texture_Lambda([this] { return ShownTexture(); });
    // clang-format off
    ChildSlot
    [
        SNew(SHorizontalBox).Visibility(EVisibility::HitTestInvisible)
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(LeftGap, 0, 0, 0)
        [
            SNew(SOverlay)
            + SOverlay::Slot()[Avatar]
            + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(STextBlock).Tag(TEXT("PlayerBadgeInitial")).Font(HudStyle::Font("Bold", InitialSize)).ColorAndOpacity(HudStyle::TextColor())
                .Visibility_Lambda([this, Avatar]
                {
                    return Avatar->GetShownTexture() || ShownName().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                })
                .Text_Lambda([this] { return FText::FromString(ShownName().Left(1).ToUpper()); })
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(NameGap, 0, RightGap, 0)
        [
            SNew(SBox).MaxDesiredWidth(MaxNameWidth)
            .Visibility_Lambda([this] { return ShownName().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
            [
                SNew(STextBlock).Tag(TEXT("PlayerBadgeName")).Font(HudStyle::ValueFont()).ColorAndOpacity(HudStyle::TextColor())
                .ShadowOffset(FVector2D(1, 1)).ShadowColorAndOpacity(HudStyle::ShadowColor)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .Text_Lambda([this] { return FText::FromString(ShownName()); })
            ]
        ]
    ];
    // clang-format on
}

FString SPlayerBadge::ShownName() const
{
    if (Name.IsSet())
        return Name.Get();
    return Online.IsValid() ? Online->GetDisplayName() : FString();
}

UTexture2D* SPlayerBadge::ShownTexture() const
{
    // The applied preferences: a pick still being edited in Settings shows here only once applied.
    return Texture.IsSet() ? Texture.Get() : PlayerAvatar::Texture(GolfSettings::Get(), Online.Get());
}
