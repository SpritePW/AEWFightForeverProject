#pragma once

#include "CoreMinimal.h"
#include "AEWArenaTools.h"
#include "Engine/Texture.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class AActor;
class IDetailsView;
class SBox;

struct FRingItemTile
{
	FAEWRingItem Item;
	TStrongObjectPtr<UTexture> Picture;
	FSlateBrush Brush;
};

struct FRingLookFilter
{
	int32 Sides = 4;
	bool bEverything = false;
};

class SRingLookPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRingLookPanel) {}
	SLATE_END_ARGS()

	virtual ~SRingLookPanel();

	void Construct(const FArguments& InArgs);

private:
	EActiveTimerReturnType Update(double CurrentTime, float DeltaTime);
	void ShowCurrentLook();
	void ShowPickedColour(const struct FPropertyChangedEvent& Event);
	TSharedRef<SWidget> MakeShapeButton(int32 Sides);
	TSharedRef<SWidget> MakeTickBox(const FText& Label, const FText& Tip, TFunction<bool()> Read, TFunction<void(bool)> Write);
	TSharedRef<SWidget> MakeArenaMenu();
	TSharedRef<SWidget> MakeItemPicker();
	TSharedRef<SWidget> MakeItemTile(TSharedRef<FRingItemTile> Tile);
	void ShowItems(EAEWRingItemKind Kind);
	void PickSpot(int32 NewSpot);
	FText GetItemsNote() const;
	bool LacksRings() const;
	void MakeRings(bool bRebuild);
	void ResetRings();
	TSharedRef<SWidget> MakeTemplateMenu();
	void UseTemplateRing(const FString& Map, const FText& Name);
	FText GetStatusText() const;

	TSharedRef<FRingLookFilter> Filter = MakeShared<FRingLookFilter>();
	TSharedPtr<IDetailsView> Details;
	TWeakObjectPtr<AActor> Shown;
	TArray<int32> Shapes;
	TArray<TSharedRef<FRingItemTile>> Tiles;
	TSharedPtr<SBox> ItemArea;
	EAEWRingItemKind ItemKind = EAEWRingItemKind::TurnbuckleCover;
	FString CurrentItem;
	int32 PadRow = 0;
	int32 Spot = 0;
	bool bSpotHasOwnItem = false;
	bool bSpotMarked = false;
	int32 MissingItems = 0;
	bool bItemsShown = false;
	bool bArenaHasRing = false;
	bool bNoRing = false;
	bool bCanUseElsewhere = false;
	bool bOctagon = false;
};
