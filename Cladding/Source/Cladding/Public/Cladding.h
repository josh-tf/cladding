#pragma once
#include "CoreMinimal.h"
#include "FGCustomizationRecipe.h"
#include "FGCustomizerSubCategory.h"
#include "FGFactoryColoringTypes.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "InstanceData.h"
#include "Module/GameWorldModule.h"
#include "Subsystem/ModSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Cladding.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogCladding, Log, All);

/** Which parts of a building change material under which skin. Cladding.cpp makes a class of this for each kind of building. */
UCLASS()
class CLADDING_API UCladdingSkins : public UFGFactorySkinActorData
{
    GENERATED_BODY()
};

/** Puts the finishes on what the game's own skins do not reach: foundations, walls and other pieces that are only drawn, not actors with
 *  components. The game saves and sends their skin all the same, so each player's game looks it up there and changes what it draws. */
UCLASS()
class CLADDING_API UCladdingPainter : public UTickableWorldSubsystem
{
    GENERATED_BODY()
  public:
    virtual bool ShouldCreateSubsystem(UObject *Outer) const override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UCladdingPainter, STATGROUP_Tickables); }

  private:
    void Paint(const UClass *Kind, const TArray<FInstanceOwnerHandlePtr> &Handles, int32 Finish, const AFGBuildable *Building = nullptr);
    /** What draws a piece, with a finish that it is right for: nearly every look ends here. */
    TSet<TPair<TObjectKey<UObject>, int32>> Right;
    TSet<TWeakObjectPtr<AActor>> Painted;
    TArray<TWeakObjectPtr<UClass>> Kinds;
    int32 NextKind = 0, Next = 0, Changed = 0, Listed = 0;
};

/** The heading over the finishes in the Customizer. The game's only one for skins says FICSMAS. */
UCLASS()
class CLADDING_API UCladdingGroup : public UFGCustomizerSubCategory
{
    GENERATED_BODY()
  public:
    UCladdingGroup();
};

/** The finishes and the game's own skin remover, which a save otherwise only has after FICSMAS. */
UCLASS()
class CLADDING_API UCladdingUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    void Fill(const TArray<TSubclassOf<UFGRecipe>> &Recipes) { mRecipes = Recipes; }
};

UCLASS()
class CLADDING_API UCladdingSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UCladdingSchematic();
    void Fill(const TArray<TSubclassOf<UFGRecipe>> &Recipes);
};

/** Server: gives the schematic to every save. */
UCLASS()
class CLADDING_API ACladdingSubsystem : public AModSubsystem
{
    GENERATED_BODY()
  public:
    ACladdingSubsystem();
    virtual void BeginPlay() override;

  private:
    void Unlock();
    FTimerHandle Retry;
};

UCLASS()
class CLADDING_API UCladdingGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UCladdingGameInstanceModule() { bRootModule = true; }
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

UCLASS()
class CLADDING_API UCladdingWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UCladdingWorldModule();
};
