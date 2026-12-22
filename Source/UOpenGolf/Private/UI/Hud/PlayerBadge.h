// SPDX-License-Identifier: MIT
#pragma once

#include "UI/Common/HeldText.h"
#include "Widgets/SCompoundWidget.h"

class UOpenGolfOnlineSubsystem;
class UTexture2D;

/**
 * A golfer beside the club button on the course: their avatar and name, in the course tiles' number font. Unbound, it
 * shows the signed-in player (a picked built-in avatar, else the account picture, else the default avatar). A round with
 * a group binds the golfer whose turn it is. Without a picture the disc shows the name's initial. The host decides when
 * it shows.
 */
class SPlayerBadge : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SPlayerBadge) {}
    SLATE_ARGUMENT(TWeakObjectPtr<UOpenGolfOnlineSubsystem>, Online)
    /** The golfer's name; unbound, the signed-in account's display name. */
    SLATE_ATTRIBUTE(FString, Name)
    /** The golfer's picture; unbound, the signed-in account's avatar. Null shows the disc and the name's initial. */
    SLATE_ATTRIBUTE(UTexture2D*, Texture)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);

    static constexpr float AvatarSize = 36.0f;
    /** A longer name ends in an ellipsis, so the toolbar stays compact. */
    static constexpr float MaxNameWidth = 220.0f;

private:
    FString ShownName() const;
    UTexture2D* ShownTexture() const;

    TWeakObjectPtr<UOpenGolfOnlineSubsystem> Online;
    TAttribute<FString> Name;
    TAttribute<UTexture2D*> Texture;
    FHeldText NameText, InitialText;
};
