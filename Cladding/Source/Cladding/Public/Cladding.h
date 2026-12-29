#pragma once
#include "CoreMinimal.h"
#include "FGCustomizationRecipe.h"
#include "FGFactoryColoringTypes.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Subsystem/ModSubsystem.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Cladding.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogCladding, Log, All);

/** Which parts of a building change material under which skin. Filled in at startup. The game reads a material's slot number from
 *  here, and the painted slot is not the same one on every model: one class for each slot it can be. */
UCLASS()
class CLADDING_API UCladdingSkins : public UFGFactorySkinActorData
{
    GENERATED_BODY()
};
UCLASS()
class CLADDING_API UCladdingSkinsSlot1 : public UCladdingSkins
{
    GENERATED_BODY()
};
UCLASS()
class CLADDING_API UCladdingSkinsSlot2 : public UCladdingSkins
{
    GENERATED_BODY()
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
