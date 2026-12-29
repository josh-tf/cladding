// In-game checks, compiled only into scripts/self-test.sh builds. 10 s after a new game starts: works out the skins of every building of the game's,
// paints some of each kind, taking turns through the finishes, and takes it off again. Save and load, and it checks what the save kept. Ends with
// "SELFTEST done". Never ship it.
#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "FGCharacterPlayer.h"
#include "FGDismantleInterface.h"
#include "FGGameState.h"
#include "Hologram/FGHologram.h"

struct FCladdingSelfTest : TSharedFromThis<FCladdingSelfTest>
{
    FCladdingSelfTest(UWorld *In) : World(In) {}
    UWorld *World;
    int32 Passes = 0, Failures = 0;
    UClass *Remover = nullptr;
    /** Those with components, those that are actors drawn by the instance manager, and pieces that are not actors at all. */
    TArray<UClass *> Machines, Poles, Pieces;
    TArray<TArray<float>> Coloured;
    TArray<TArray<TPair<UStaticMeshComponent *, UMaterialInterface *>>> Lit;
    TArray<AFGBuildable *> Built;
    /** How big each was, and where its parts stood, before it was painted. */
    TMap<AFGBuildable *, FString> Shape;
    /** Where each piece stood before it was painted. */
    TArray<TArray<FTransform>> Stood;
    TArray<TArray<const FInstanceOwnershipHandle *>> Held;

    void Check(bool bPass, const FString &What)
    {
        ++(bPass ? Passes : Failures);
        UE_LOG(LogCladding, Display, TEXT("SELFTEST %s: %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What);
    }
    void Later(void (FCladdingSelfTest::*Step)())
    {
        FTimerHandle Timer; // the painter goes round in between
        World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateLambda([Self = AsShared(), Step] { ((*Self).*Step)(); }), 3.f, false);
    }
    static int32 Turn(const UObject *Kind) { return GetTypeHash(Kind->GetName()) % Cladding::Loaded.Num(); }
    static FFactoryCustomizationData Skinned(UClass *Skin)
    {
        FFactoryCustomizationData Data;
        Data.SkinDesc = Skin;
        Data.NeedsSkinUpdate = true;
        return Data;
    }
    /** Holds what is shown now against the game's own material with this finish on it, or without for INDEX_NONE. */
    static void Compare(const UMaterialInterface *Shown, const UMaterialInterface *Stock, int32 Finish, int32 &Ours, int32 &Wrong)
    {
        const UMaterialInterface *Cover = Cladding::Covered(Stock, Finish);
        Ours += Cladding::Ours.Contains(Shown);
        Wrong += Shown != (Cover ? Cover : Stock);
    }
    void Look(const FString &Name, int32 Finish, int32 Ours, int32 Wrong)
    {
        Check((Ours > 0) == (Finish != INDEX_NONE) && Wrong == 0, FString::Printf(TEXT("%s shows %s: %d parts of ours, %d wrong"), *Name, Finish == INDEX_NONE ? TEXT("its own") : Cladding::Finishes[Finish], Ours, Wrong));
    }
    void LookAtHandles(const UClass *Kind, const TArray<const FInstanceHandle *> &Handles, int32 Finish, int32 &Ours, int32 &Wrong)
    {
        const TArray<FInstanceData> Parts = Cladding::Parts(Kind);
        for (int32 Index = 0; Index < Handles.Num(); ++Index)
        {
            const ULightweightHierarchicalInstancedStaticMeshComponent *Drawn = Handles[Index]->IsInstanced() ? Handles[Index]->GetInstanceComponent() : nullptr;
            if (!Drawn || !Parts.IsValidIndex(Index) || Drawn->GetStaticMesh() != Parts[Index].StaticMesh)
            {
                ++Wrong;
                continue;
            }
            for (int32 Slot = 0; Slot < Drawn->GetNumMaterials(); ++Slot)
                Compare(Drawn->GetMaterial(Slot), Parts[Index].OverridenMaterials.IsValidIndex(Slot) && Parts[Index].OverridenMaterials[Slot] ? Parts[Index].OverridenMaterials[Slot].Get() : Parts[Index].StaticMesh->GetMaterial(Slot), Finish, Ours, Wrong);
        }
    }
    static FString ShapeOf(const AFGBuildable *Building)
    {
        TArray<FString> All;
        for (const UMeshComponent *Mesh : TInlineComponentArray<UMeshComponent *>(Building))
        {
            const auto *Static = Cast<UStaticMeshComponent>(Mesh);
            All.Add(Mesh->GetName() + TEXT(" ") + GetNameSafe(Static ? Static->GetStaticMesh() : nullptr) + TEXT(" ") + Mesh->GetRelativeTransform().ToHumanReadableString() + (Static ? Static->Bounds.GetBox().ToString() : FString()));
        }
        All.Sort();
        return FString::Join(All, TEXT("; "));
    }
    void LookAt(AFGBuildable *Building, int32 Finish, const TCHAR *When)
    {
        if (const FString Now = ShapeOf(Building); Now != Shape.FindOrAdd(Building, Now))
            Check(false, FString::Printf(TEXT("%s changed shape %s: %s, was %s"), *Building->GetClass()->GetName(), When, *Now, *Shape[Building]));
        else
            Check(true, Building->GetClass()->GetName() + TEXT(" keeps its size ") + When);
        int32 Ours = 0, Wrong = 0;
        TArray<UMeshComponent *> Templates;
        UFGBlueprintFunctionLibrary::GetAllMeshComponentsInClass(Building->GetClass(), Templates);
        for (const UMeshComponent *Template : Templates)
            for (const UMeshComponent *Mesh : TInlineComponentArray<UMeshComponent *>(Building))
                if (Mesh->GetName() == Template->GetName().Replace(TEXT("_GEN_VARIABLE"), TEXT("")))
                    for (int32 Slot = 0; Slot < Template->GetNumMaterials(); ++Slot)
                        if (Finish == INDEX_NONE || Cladding::Covered(Template->GetMaterial(Slot), Finish)) // lights change theirs as they work
                            Compare(Mesh->GetMaterial(Slot), Finish == INDEX_NONE && !Cladding::Ours.Contains(Mesh->GetMaterial(Slot)) ? Mesh->GetMaterial(Slot) : Template->GetMaterial(Slot), Finish, Ours, Wrong);
        int32 Has = 0, Lost = 0; // the swatch's colours, which some finishes wear: slots 0 to 5 of what each part is drawn with
        for (const auto *Part : TInlineComponentArray<UFGColoredInstanceMeshProxy *>(Building))
            if (!Part->mBlockColoring && Part->GetStaticMesh())
            {
                const TArray<float> Data = Part->mInstanceHandle.IsInstanced() ? Part->mInstanceHandle.GetCustomData() : Part->GetCustomPrimitiveData().Data;
                const bool bColoured = Data.Num() > 5 && Data[0] + Data[1] + Data[2] > 0 && Data[3] + Data[4] + Data[5] > 0;
                ++(bColoured ? Has : Lost);
                if (!bColoured)
                    UE_LOG(LogCladding, Display, TEXT("SELFTEST lost %s %s: %d, %s"), *Building->GetClass()->GetName(), *GetNameSafe(Building->GetCustomizationData_Native().SwatchDesc), Part->mInstanceHandle.IsInstanced(), *FString::JoinBy(Data, TEXT(","), [](float Each) { return FString::SanitizeFloat(Each); }));
            }
        Check(Lost == 0, FString::Printf(TEXT("%s has its swatch's colours %s: %d parts do, %d do not"), *Building->GetClass()->GetName(), When, Has, Lost));
        TArray<const FInstanceHandle *> Handles;
        const FInstanceHandleArray All = Building->GetLightweightInstanceHandles();
        for (const FInstanceHandlePtr &Each : All.HandleArray)
            Handles.Add(Each.Get());
        LookAtHandles(Building->GetClass(), Handles, Finish, Ours, Wrong);
        Look(Building->GetClass()->GetName() + TEXT(" ") + When, Finish, Ours, Wrong);
    }
    AFGLightweightBuildableSubsystem *Lightweights() const { return AFGLightweightBuildableSubsystem::Get(World); }
    void LookAt(UClass *Kind, int32 Index, int32 Finish, const TCHAR *When)
    {
        const FRuntimeBuildableInstanceData *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Index);
        const FString Name = FString::Printf(TEXT("%s %d %s"), *Kind->GetName(), Index, When);
        if (!Piece || !Piece->IsValid())
            return Check(false, Name + TEXT(" is there"));
        TArray<const FInstanceHandle *> Handles;
        for (const FInstanceOwnerHandlePtr &Each : Piece->Handles)
            Handles.Add(Each.Get());
        int32 Ours = 0, Wrong = 0;
        LookAtHandles(Kind, Handles, Finish, Ours, Wrong);
        Look(Name, Finish, Ours, Wrong);
        // A hit on it has to lead back to it, or it can no longer be aimed at.
        const FVector At = Handles[0]->GetWorldTransform().TransformPosition(Handles[0]->GetInstanceComponent()->GetStaticMesh()->GetBounds().Origin);
        FHitResult Hit;
        FInstanceHandle Found;
        FLightweightBuildableInstanceRef Ref;
        const bool bHit = World->LineTraceSingleByChannel(Hit, At + FVector(13, 17, 3000), At + FVector(13, 17, -3000), ECC_Visibility) && AAbstractInstanceManager::GetInstanceManager(World)->ResolveHit(Hit, Found) && AFGLightweightBuildableSubsystem::ResolveLightweightInstance(Found, Ref);
        Check(bHit && Found.GetHandleID() == Handles[0]->GetHandleID() && Found.GetInstanceComponent() == Handles[0]->GetInstanceComponent(), Name + TEXT(" can be aimed at"));
    }

    /** Every part of every building that a mod adds, and whether a finish changes it: "SELFTEST part: mesh | slot | material | master | painted | kinds". */
    void SurveyMods()
    {
        TArray<FAssetData> All;
        FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAllAssets(All);
        for (const FAssetData &Each : All)
            if (const FString Name = Each.AssetName.ToString(); Name.StartsWith(TEXT("Build_")) && !Each.PackageName.ToString().StartsWith(TEXT("/Game/")))
                LoadClass<AFGBuildable>(nullptr, *(Each.PackageName.ToString() + TEXT(".") + (Name.EndsWith(TEXT("_C")) ? Name : Name + TEXT("_C"))), nullptr, LOAD_Quiet | LOAD_NoWarn);
        TMap<FString, TArray<FString>> Lines;
        for (TObjectIterator<UClass> It; It; ++It)
        {
            const FString Path = It->GetPathName();
            if (!It->IsChildOf<AFGBuildable>() || It->HasAnyClassFlags(CLASS_Abstract | CLASS_NewerVersionExists) || Path.StartsWith(TEXT("/Game/")) || Path.StartsWith(TEXT("/Script/FactoryGame.")) || Path.StartsWith(TEXT("/Engine")))
                continue;
            int32 Slots = 0;
            const auto Note = [&](const UObject *Mesh, const TCHAR *How, const FString &Component, int32 Slot, const UMaterialInterface *Stock) {
                ++Slots;
                const UMaterial *Master = Stock ? Stock->GetMaterial() : nullptr;
                Lines.FindOrAdd(FString::Printf(TEXT("%s | %s %d | %s | %s | %s"), *GetNameSafe(Mesh), How, Slot, *GetNameSafe(Stock), *GetNameSafe(Master), Cladding::Covered(Stock, 0) ? TEXT("painted") : TEXT("kept"))).AddUnique(It->GetName() + Component);
            };
            TArray<UMeshComponent *> Meshes;
            UFGBlueprintFunctionLibrary::GetAllMeshComponentsInClass(*It, Meshes);
            for (const UMeshComponent *Mesh : Meshes)
            {
                const auto *Static = Cast<UStaticMeshComponent>(Mesh);
                for (int32 Slot = 0; Mesh && Slot < Mesh->GetNumMaterials(); ++Slot)
                    Note(Static ? static_cast<const UObject *>(Static->GetStaticMesh()) : Mesh, TEXT("component"), TEXT(".") + Mesh->GetName().Replace(TEXT("_GEN_VARIABLE"), TEXT("")), Slot, Mesh->GetMaterial(Slot));
            }
            for (const FInstanceData &Part : Cladding::Parts(*It))
                for (int32 Slot = 0; Part.StaticMesh && Slot < Part.StaticMesh->GetStaticMaterials().Num(); ++Slot)
                    Note(Part.StaticMesh, TEXT("instance"), FString(), Slot, Part.OverridenMaterials.IsValidIndex(Slot) && Part.OverridenMaterials[Slot] ? Part.OverridenMaterials[Slot].Get() : Part.StaticMesh->GetMaterial(Slot));
            UE_LOG(LogCladding, Display, TEXT("SELFTEST kind: %s | %s | %d slots"), *Path, Cladding::SkinsFor(*It) ? TEXT("wears") : TEXT("cannot"), Slots);
        }
        for (const auto &[Line, Kinds] : Lines)
            UE_LOG(LogCladding, Display, TEXT("SELFTEST part: %s | %d | %s"), *Line, Kinds.Num(), *FString::Join(TArray<FString>(Kinds.GetData(), FMath::Min(3, Kinds.Num())), TEXT(" ")));
    }
    void Survey()
    {
        SurveyMods();
        auto &Assets = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
        TArray<FAssetData> All;
        for (const TCHAR *Folder : {TEXT("/Game/FactoryGame/Buildable"), TEXT("/Game/FactoryGame/Prototype/Buildable")})
            Assets.GetAssetsByPath(Folder, All, true);
        int32 Kinds = 0;
        TArray<FString> Not;
        for (const FAssetData &Each : All)
            if (const FString Name = Each.AssetName.ToString(); Name.StartsWith(TEXT("Build_")))
                if (UClass *Kind = LoadClass<AFGBuildable>(nullptr, *(Each.PackageName.ToString() + TEXT(".") + (Name.EndsWith(TEXT("_C")) ? Name : Name + TEXT("_C")))))
                {
                    ++Kinds;
                    if (!Cladding::SkinsFor(Kind))
                        Not.Add(Kind->GetName());
                }
        Check(Kinds > 500 && Not.Num() < Kinds / 5, FString::Printf(TEXT("%d of %d kinds can wear them"), Kinds - Not.Num(), Kinds));
        for (int32 First = 0; First < Not.Num(); First += 6)
            UE_LOG(LogCladding, Display, TEXT("SELFTEST cannot: %s"), *FString::Join(TArray<FString>(Not.GetData() + First, FMath::Min(6, Not.Num() - First)), TEXT(" ")));
    }
    void Run()
    {
        Remover = LoadClass<UFGFactoryCustomizationDescriptor_Skin>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Skins/SkinDesc_Remover.SkinDesc_Remover_C"));
        const auto Heading = [](UClass *Worn) {
            TArray<TSubclassOf<UFGCategory>> Groups;
            Worn->GetDefaultObject<UFGItemDescriptor>()->GetSubCategoriesFromInstance(Groups);
            return Groups.Num() == 1 ? UFGCategory::GetCategoryName(Groups[0]).ToString() : FString();
        };
        Check(Heading(Remover) == TEXT("Cladding"), TEXT("the skin remover is under our heading"));
        UClass *Tab = LoadClass<UFGCategory>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/CC_Skin.CC_Skin_C"));
        Check(GetNameSafe(UFGCategory::GetCategoryIcon(Tab).GetResourceObject()) == TEXT("T_SkinsTab"), TEXT("the Skins tab has our picture"));
        for (const auto &Each : Cladding::Loaded)
            Check(Heading(Each.Skin) == TEXT("Cladding"), GetNameSafe(Each.Skin) + TEXT(" is under our heading"));
        const auto Load = [this](TArray<UClass *> &To, std::initializer_list<const TCHAR *> Paths) {
            for (const TCHAR *Path : Paths)
            {
                UClass *Kind = LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/%s.%s_C"), Path, *FPaths::GetCleanFilename(Path)));
                Check(Kind != nullptr, FString(TEXT("found ")) + Path);
                if (Kind)
                    To.Add(Kind);
            }
        };
        Load(Machines, {TEXT("Buildable/Factory/ConstructorMk1/Build_ConstructorMk1"), TEXT("Buildable/Factory/StorageContainerMk1/Build_StorageContainerMk1"), TEXT("Buildable/Factory/GeneratorCoal/Build_GeneratorCoal"), TEXT("Buildable/Factory/ResourceSink/Build_ResourceSink")});
        if (FModuleManager::Get().IsModuleLoaded(TEXT("Hyperstorage"))) // only if that mod is here too
            for (const TCHAR *Name : {TEXT("HyperstorageVault"), TEXT("HyperstorageTankSmall"), TEXT("HyperstorageTankOil")})
            {
                UClass *Kind = FindObject<UClass>(nullptr, *FString::Printf(TEXT("/Script/Hyperstorage.%s"), Name));
                Check(Kind != nullptr, FString(TEXT("found ")) + Name);
                if (Kind)
                    Machines.Add(Kind);
            }
        for (const TCHAR *Tier : {TEXT(""), TEXT("Mk1"), TEXT("Flux")}) // and Hypermachines' sink, whose drum moves
            if (UClass *Kind = LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("/Hypermachines/Build_HyperAwesomeSink%s.Build_HyperAwesomeSink%s_C"), Tier, Tier), nullptr, LOAD_Quiet | LOAD_NoWarn))
                Machines.Add(Kind);
        Load(Poles, {TEXT("Buildable/Factory/PowerPoleMk1/Build_PowerPoleMk1"), TEXT("Buildable/Factory/CA_Splitter/Build_ConveyorAttachmentSplitter")});
        Load(Pieces, {TEXT("Buildable/Building/Foundation/Build_Foundation_8x4_01"), TEXT("Buildable/Building/Wall/Build_Wall_8x4_01"), TEXT("Buildable/Building/Wall/ConcreteWallSet/Build_Wall_Concrete_8x4"), TEXT("Buildable/Building/Foundation/Build_PillarMiddle")});
        // One that is not is gone after a map change, and SML then crashes on it while loading a save.
        for (UFGUnlock *Unlock : UFGSchematic::GetUnlocks(UCladdingSchematic::StaticClass()))
            for (const TSubclassOf<UFGRecipe> &Recipe : CastChecked<UFGUnlockRecipe>(Unlock)->GetRecipesToUnlock())
                Check(Recipe && Recipe->IsRooted(), GetNameSafe(Recipe) + TEXT(" stays loaded"));
        for (const TCHAR *Finish : Cladding::Finishes)
        {
            UClass *Recipe = Cladding::Class(TEXT("Recipe"), Finish);
            Check(Recipe && AFGRecipeManager::Get(World)->IsRecipeAvailable(Recipe), FString(Finish) + TEXT(" is unlocked"));
            Check(Recipe && UFGCustomizationRecipe::GetCustomizationDescriptor(Recipe) == Cladding::Skin(Finish), FString(Finish) + TEXT(" recipe gives its skin"));
            const FText Name = UFGItemDescriptor::GetItemName(Cladding::Skin(Finish)), About = UFGItemDescriptor::GetItemDescription(Cladding::Skin(Finish));
            Check(!Name.IsEmpty() && !About.IsEmpty(), FString::Printf(TEXT("%s is called \"%s\": %s"), Finish, *Name.ToString(), *About.ToString()));
        }
        TArray<UClass *> Actors = Machines;
        Actors.Append(Poles);
        for (TActorIterator<AFGBuildable> It(World); It; ++It)
            if (Actors.Contains(It->GetClass()) && It->GetActorLocation().Z > 50000)
                Built.Add(*It);
        if (Built.Num())
        {
            Check(Built.Num() == Actors.Num() * 2, FString::Printf(TEXT("the save kept %d of %d"), Built.Num(), Actors.Num() * 2));
            return Loaded();
        }
        Survey();
        double X = 0;
        for (UClass *Kind : Actors)
            for (int32 Copy = 0; Copy < 2; ++Copy)
            {
                const FTransform At(FVector(X += 5000, 0, 60000));
                auto *Building = Cast<AFGBuildable>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Kind, At));
                Check(Building != nullptr, TEXT("built ") + Kind->GetName());
                if (!Building)
                    continue;
                Building->FinishSpawning(At);
                Check(Building->GetFactorySkinClass_Native() && Building->GetFactorySkinClass_Native() == Cladding::SkinsFor(Kind), Kind->GetName() + TEXT(" knows the skins"));
                Built.Add(Building);
            }
        for (const int32 Number : {NAME_NO_NUMBER_INTERNAL, NAME_EXTERNAL_TO_INTERNAL(2)}) // the game crashes on a painted mesh whose name ends in a number
        {
            FInstanceData Part = Cladding::Parts(Pieces[0])[0];
            auto *Mesh = NewObject<UStaticMesh>(GetTransientPackage(), FName(TEXT("SM_CladdingTest"), Number));
            Mesh->SetStaticMaterials(Part.StaticMesh->GetStaticMaterials());
            Part.StaticMesh = Mesh;
            Check((Cladding::Materials(Part, 0) != Part.OverridenMaterials) == (Number == NAME_NO_NUMBER_INTERNAL), Mesh->GetName() + TEXT(" is painted only if it is safe"));
        }
        // Four of each: one stays plain, one is painted, one is painted and cleaned, one is painted twice.
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy)
            {
                FRuntimeBuildableInstanceData Piece;
                Piece.Transform = FTransform(FRotator(0, 30 * Copy, 0), FVector(X += 5000, 0, 60000));
                Piece.BuiltWithRecipe = Lightweights()->GetBuiltWithRecipeForBuildableClass(Kind);
                if (!Piece.BuiltWithRecipe)
                    Piece.BuiltWithRecipe = Cladding::Class(TEXT("Recipe"), Cladding::Finishes[0]); // any will do for a test
                Check(Lightweights()->AddFromBuildableInstanceData(Kind, Piece) == Copy, FString::Printf(TEXT("built %s %d"), *Kind->GetName(), Copy));
            }
        Later(&FCladdingSelfTest::Paint);
    }
    void Paint()
    {
        for (AFGBuildable *Building : Built)
        {
            LookAt(Building, INDEX_NONE, TEXT("new"));
            Building->SetCustomizationData_Native(Skinned(Cladding::Loaded[Turn(Building->GetClass())].Skin));
        }
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy)
            {
                LookAt(Kind, Copy, INDEX_NONE, TEXT("new"));
                TArray<FTransform> &Places = Stood.AddDefaulted_GetRef();
                auto &Handles = Held.AddDefaulted_GetRef();
                if (const auto *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Copy))
                    for (const FInstanceOwnerHandlePtr &Each : Piece->Handles)
                    {
                        Places.Add(Each->GetWorldTransform());
                        Handles.Add(Each.Get());
                    }
                if (Copy)
                    Lightweights()->SetCustomizationDataOnInstance(Kind, Skinned(Cladding::Loaded[Turn(Kind)].Skin), Copy);
                Coloured.Add(Colours(Kind, Copy));
                Check(!Copy || Coloured.Last().ContainsByPredicate([](float Each) { return Each != 0; }), FString::Printf(TEXT("%s %d has colours"), *Kind->GetName(), Copy));
            }
        Later(&FCladdingSelfTest::Clean);
    }
    void Clean()
    {
        for (int32 Index = 0; Index < Built.Num(); ++Index)
        {
            LookAt(Built[Index], Turn(Built[Index]->GetClass()), TEXT("painted"));
            Lit.Add(Light(Built[Index]));
            if (Index % 2)
                Built[Index]->SetCustomizationData_Native(Skinned(Remover));
        }
        int32 Row = 0;
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy, ++Row)
            {
                LookAt(Kind, Copy, Copy ? Turn(Kind) : INDEX_NONE, TEXT("painted"));
                bool bSame = true;
                if (const auto *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Copy))
                    for (int32 Part = 0; Part < Piece->Handles.Num(); ++Part)
                        bSame &= Piece->Handles[Part].Get() == Held[Row][Part] && Piece->Handles[Part]->GetWorldTransform().Equals(Stood[Row][Part], .01);
                Check(bSame, FString::Printf(TEXT("%s %d stayed where it was"), *Kind->GetName(), Copy));
                Check(Coloured[Row] == Colours(Kind, Copy), FString::Printf(TEXT("%s %d kept its colours painted"), *Kind->GetName(), Copy));
                if (Copy > 1)
                    Lightweights()->SetCustomizationDataOnInstance(Kind, Skinned(Copy == 2 ? Remover : Cladding::Loaded[(Turn(Kind) + 1) % Cladding::Loaded.Num()].Skin), Copy);
                Coloured[Row] = Colours(Kind, Copy);
            }
        Later(&FCladdingSelfTest::Finish);
    }
    void Finish()
    {
        for (int32 Index = 0; Index < Built.Num(); ++Index)
        {
            LookAt(Built[Index], Index % 2 ? INDEX_NONE : Turn(Built[Index]->GetClass()), TEXT("cleaned"));
            Same(Lit[Index], Index % 2 ? TEXT("after a reset") : TEXT("while painted"));
        }
        int32 Row = 0;
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy, ++Row)
            {
                LookAt(Kind, Copy, Wears(Kind, Copy), TEXT("cleaned"));
                Check(Coloured[Row] == Colours(Kind, Copy), FString::Printf(TEXT("%s %d kept its colours cleaned"), *Kind->GetName(), Copy));
            }
        OwnLook();
        for (int32 Index = 0; Index < Machines.Num() * 2; ++Index)
            TryOn(Built[Index], Index % 2 ? INDEX_NONE : Turn(Built[Index]->GetClass()));
        Trial();
    }
    /** A look that a mod gives a building once it stands, as Hyperpipes does, comes back when a finish is taken off. */
    void OwnLook()
    {
        auto *Theirs = LoadObject<UMaterialInterface>(nullptr, TEXT("/Cladding/MI_Baked_Oak.MI_Baked_Oak")); // any that is not the game's
        for (UClass *Kind : Machines)
        {
            const FTransform At(FVector(0, -5000.0 * (Machines.Find(Kind) + 1), 60000));
            auto *Building = Cast<AFGBuildable>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Kind, At));
            Building->FinishSpawning(At);
            TArray<TPair<UMeshComponent *, int32>> Changed;
            for (UMeshComponent *Mesh : TInlineComponentArray<UMeshComponent *>(Building))
                for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
                    if (!Mesh->GetMaterial(Slot)->IsA<UMaterialInstanceDynamic>() && Cladding::Covered(Mesh->GetMaterial(Slot), 0)) // a gauge has one of those
                    {
                        Mesh->SetMaterial(Slot, Theirs);
                        Changed.Emplace(Mesh, Slot);
                    }
            const auto Show = [&Changed](const auto &Right) { return Changed.Num() && Algo::AllOf(Changed, [&Right](const auto &Each) { return Right(Each.Key->GetMaterial(Each.Value)); }); };
            for (const int32 Finish : {0, 1})
            {
                Building->SetCustomizationData_Native(Skinned(Cladding::Loaded[Finish].Skin));
                Check(Show([](const UMaterialInterface *Each) { return Cladding::Ours.Contains(Each); }), Kind->GetName() + TEXT(" with a mod's own look takes ") + Cladding::Finishes[Finish]);
            }
            const auto Drawn = [&Changed] { return Algo::CountIf(Changed, [](const auto &Each) { const auto *Proxy = Cast<UFGColoredInstanceMeshProxy>(Each.Key); return Proxy && Proxy->mInstanceHandle.IsInstanced(); }); };
            const int32 Before = Drawn();
            Building->SetCustomizationData_Native(Skinned(Remover));
            Check(Drawn() == Before, FString::Printf(TEXT("%s has as many parts drawn as instances, %d, after a reset"), *Kind->GetName(), Before));
            Check(Show([Theirs](const UMaterialInterface *Each) { return Each == Theirs; }), Kind->GetName() + TEXT(" has the mod's own look back"));
            Building->Destroy();
        }
    }
    /** The swatch colours of a piece that the instance manager draws, which its instances carry. */
    TArray<float> Colours(UClass *Kind, int32 Copy)
    {
        TArray<float> All;
        if (const auto *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Copy))
            for (const FInstanceOwnerHandlePtr &Each : Piece->Handles)
                if (const auto *Drawn = Each && Each->IsInstanced() ? Each->GetInstanceComponent() : nullptr)
                    for (int32 At = 0; At < Drawn->NumCustomDataFloats; ++At)
                        All.Add(Drawn->PerInstanceSMCustomData[Each->GetHandleID() * Drawn->NumCustomDataFloats + At]);
        return All;
    }
    using FColours = TArray<TPair<UStaticMeshComponent *, UMaterialInterface *>>;
    /** The lamps on a mod's ports and a tank's gauges, which no finish changes. One that shows a fluid has a material of its own; the others get one their class lacks, as a port with a rule does. */
    static FColours Light(AFGBuildable *Building)
    {
        FColours All;
        for (auto *Mesh : TInlineComponentArray<UStaticMeshComponent *>(Building))
            if (Mesh->GetName().EndsWith(TEXT("Light")) || Mesh->GetName().StartsWith(TEXT("Gauge")) || Mesh->GetName().StartsWith(TEXT("Band")))
            {
                if (!Mesh->GetMaterial(0)->IsA<UMaterialInstanceDynamic>())
                    Mesh->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")));
                All.Emplace(Mesh, Mesh->GetMaterial(0));
            }
        return All;
    }
    void Same(const FColours &Before, const TCHAR *When)
    {
        for (const auto &[Mesh, Material] : Before)
            Check(Mesh->GetMaterial(0) == Material, FString::Printf(TEXT("%s %s kept its %s %s"), *Mesh->GetOwner()->GetClass()->GetName(), *Mesh->GetName(), Material->IsA<UMaterialInstanceDynamic>() ? TEXT("fluid") : TEXT("colour"), When));
    }
    /** Aiming the Customizer at a building shows another finish on it, moving parts and all; aiming away and putting it away both bring back its own look. */
    /** The two swatch colours that each part of a machine is drawn with. */
    static TArray<float> Swatched(AFGBuildable *Building)
    {
        TArray<float> All;
        for (const auto *Part : TInlineComponentArray<UFGColoredInstanceMeshProxy *>(Building))
        {
            const TArray<float> Data = Part->mInstanceHandle.IsInstanced() ? Part->mInstanceHandle.GetCustomData() : Part->GetCustomPrimitiveData().Data;
            All.Append(Data.GetData(), FMath::Min(Data.Num(), 6));
        }
        return All;
    }
    void TryOn(AFGBuildable *Building, int32 Finish)
    {
        auto *Buildings = AFGBuildableSubsystem::Get(World);
        const FString Name = Building->GetClass()->GetName();
        Check(Buildings->mPreviewSkinsOnBuildablesList.Contains(Building->GetClass()), Name + TEXT(" is tried on itself, not on a copy that stands still"));
        const FColours Before = Light(Building);
        const TArray<float> Own = Swatched(Building);
        const int32 Other = (Turn(Building->GetClass()) + 1) % Cladding::Loaded.Num();
        for (const bool bAway : {false, true})
        {
            FFactoryCustomizationData Data = Skinned(Cladding::Loaded[Other].Skin);
            Data.Initialize(World->GetGameState<AFGGameState>()); // as the build gun does: without its colours it is passed over
            if (bAway) // a swatch tried on first, without looking away
            {
                FFactoryCustomizationData Swatch;
                Swatch.SwatchDesc = LoadClass<UFGFactoryCustomizationDescriptor_Swatch>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Swatches/SwatchDesc_Slot5.SwatchDesc_Slot5_C"));
                Swatch.Initialize(World->GetGameState<AFGGameState>());
                Buildings->ApplyCustomizationPreview(Building, Swatch);
                Check(Swatched(Building) != Own, Name + TEXT(" shows a swatch that is tried on"));
            }
            Buildings->ApplyCustomizationPreview(Building, Data);
            LookAt(Building, Other, TEXT("tried on"));
            Check(Swatched(Building) == Own, Name + (bAway ? TEXT(" keeps its own colours under a finish tried after a swatch") : TEXT(" keeps its own colours under a finish tried on")));
            if (bAway)
                Buildings->ClearAllCustomizationPreviews();
            else
                Buildings->ClearCustomizationPreview(Building);
            LookAt(Building, Finish, bAway ? TEXT("with the gun put away") : TEXT("aimed away from"));
        }
        Same(Before, TEXT("after previews"));
    }
    static int32 Wears(UClass *Kind, int32 Copy) { return Copy == 1 ? Turn(Kind) : Copy == 3 ? (Turn(Kind) + 1) % Cladding::Loaded.Num() : INDEX_NONE; }
    void Loaded()
    {
        int32 Kept = 0;
        for (TActorIterator<AFGBuildable> It(World); It; ++It)
            if (FMath::IsNearlyEqual(It->GetActorLocation().Y, 40000, 1) && It->GetActorLocation().Z > 50000)
            {
                int32 Ours = 0, Others = 0;
                for (const auto *Each : Drawn(*It))
                    for (int32 Slot = 0; Slot < Each->GetNumMaterials(); ++Slot)
                        if (const auto *Shown = Each->GetMaterial(Slot); Cladding::Ours.Contains(Shown))
                            ++(Shown->GetName().StartsWith(Cladding::Finishes[Turn(It->GetClass())]) ? Ours : Others);
                Check(Ours && !Others, FString::Printf(TEXT("trial %s after loading: %d of ours, %d of another finish"), *It->GetClass()->GetName(), Ours, Others));
                ++Kept;
            }
        Check(Kept == TrialKinds, FString::Printf(TEXT("trial: the save kept %d of %d"), Kept, TrialKinds));
        for (AFGBuildable *Building : Built)
            LookAt(Building, FMath::RoundToInt(Building->GetActorLocation().X / 5000) % 2 ? Turn(Building->GetClass()) : INDEX_NONE, TEXT("after loading"));
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy)
                LookAt(Kind, Copy, Wears(Kind, Copy), TEXT("after loading"));
        // Taking one away moves the last of its kind into its place.
        for (UClass *Kind : Pieces)
        {
            Lightweights()->RemoveByInstanceIndex(Kind, 1);
            LookAt(Kind, 3, Wears(Kind, 3), TEXT("with another gone"));
        }
        Done();
    }
    // Belts, pipes and lifts: painted, held against their own look, cleaned, painted twice, and taken away.
    struct FLine { AFGBuildable *Building; TArray<TArray<UMaterialInterface *>> Own; TArray<TArray<float>> Floats; FString Name; };
    TArray<FLine> Lines;
    static TArray<const ULightweightHierarchicalInstancedStaticMeshComponent *> Drawn(const AFGBuildable *Building, TArray<TArray<float>> *Floats = nullptr)
    {
        TArray<const ULightweightHierarchicalInstancedStaticMeshComponent *> All;
        const FInstanceHandleArray Handles = Building->GetLightweightInstanceHandles();
        for (const FInstanceHandlePtr &Each : Handles.HandleArray)
            if (const auto *One = Each && Each->IsInstanced() ? Each->GetInstanceComponent() : nullptr)
            {
                All.Add(One);
                const int32 Count = One->NumCustomDataFloats, First = Each->GetHandleID() * Count;
                if (Floats)
                    Floats->Add(One->PerInstanceSMCustomData.IsValidIndex(First + Count - 1) ? TArray<float>(One->PerInstanceSMCustomData.GetData() + First, Count) : TArray<float>());
            }
        return All;
    }
    AFGBuildable *Lay(const TCHAR *Path, const FVector &Place, bool bNote = true)
    {
        UClass *Kind = LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("%s.%s_C"), Path, *FPaths::GetCleanFilename(Path)), nullptr, LOAD_Quiet | LOAD_NoWarn);
        if (!Kind)
        {
            Check(false, FString(TEXT("trial without ")) + Path);
            return nullptr;
        }
        const FTransform At(Place);
        auto *Out = Cast<AFGBuildable>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Kind, At));
        TArray<FSplinePointData> Bend = {FSplinePointData(FVector::ZeroVector, FVector(900, 0, 0)), FSplinePointData(FVector(800, 500, 200), FVector(0, 900, 0))};
        if (auto *Belt = Cast<AFGBuildableConveyorBelt>(Out))
            *Belt->GetMutableSplinePointData() = Bend;
        if (auto *Pipe = Cast<AFGBuildablePipeline>(Out))
            *Pipe->GetMutableSplinePointData() = Bend;
        if (Out->IsA<AFGBuildableConveyorLift>())
            *FindFProperty<FStructProperty>(AFGBuildableConveyorLift::StaticClass(), TEXT("mTopTransform"))->ContainerPtrToValuePtr<FTransform>(Out) = FTransform(FVector(0, 0, 1000));
        Out->FinishSpawning(At);
        if (bNote)
            Lines.Add({Out, {}, {}, Kind->GetName()});
        return Out;
    }
    static constexpr int32 TrialKinds = 19;
    static FString Vanilla(const TCHAR *Kind) { return FString::Printf(TEXT("/Game/FactoryGame/Buildable/Factory/%s/Build_%s"), *FString(Kind).Replace(TEXT("MK2"), TEXT("Mk2"), ESearchCase::CaseSensitive), Kind); }
    void Trial()
    {
        TArray<FString> Paths = {TEXT("/Hyperbelt/Build_HyperbeltMk1"), TEXT("/Hyperbelt/Build_HyperbeltMk7"), TEXT("/Hyperbelt/Build_HyperliftMk1"), TEXT("/Hyperbelt/Build_HyperliftMk7"), TEXT("/Hyperpipes/Build_HyperpipeMk1"), Vanilla(TEXT("Pipeline")), Vanilla(TEXT("PipelineMK2"))};
        for (int32 Tier = 1; Tier <= 6; ++Tier)
            for (const TCHAR *Kind : {TEXT("Belt"), TEXT("Lift")})
                Paths.Add(Vanilla(*FString::Printf(TEXT("Conveyor%sMk%d"), Kind, Tier)));
        check(Paths.Num() == TrialKinds);
        for (int32 Index = 0; Index < Paths.Num(); ++Index)
            Lay(*Paths[Index], FVector(5000 * (Index + 1), 40000, 60000));
        Later(&FCladdingSelfTest::TrialPaint);
    }
    /** Painted, only what moves, the lights and a slot that nothing uses may still show the game's look, at any distance. */
    void Covers(const TArray<const ULightweightHierarchicalInstancedStaticMeshComponent *> &Shown, int32 Finish, const FString &Name)
    {
        TSet<FString> Not;
        for (const auto *Each : Shown)
            for (int32 Slot = 0; Finish != INDEX_NONE && Slot < Each->GetNumMaterials(); ++Slot)
                if (const FString Now = GetNameSafe(Each->GetMaterial(Slot)); !Cladding::Ours.Contains(Each->GetMaterial(Slot)) && !Now.Contains(TEXT("Strip")) && !Now.StartsWith(TEXT("MI_HyperbeltMk")) && !Now.StartsWith(TEXT("MI_HyperliftMk")) && Now != TEXT("WorldGridMaterial"))
                    Not.Add(Now);
        Check(Not.IsEmpty(), FString::Printf(TEXT("trial %s covers all that should be, not: %s"), *Name, *FString::Join(Not, TEXT(" "))));
    }
    void TrialLook(FLine &Line, int32 Finish, const TCHAR *When)
    {
        TArray<TArray<float>> Floats;
        const auto Shown = Drawn(Line.Building, &Floats);
        int32 Ours = 0, Wrong = 0;
        TSet<FString> What;
        for (int32 Index = 0; Index < Shown.Num(); ++Index)
            for (int32 Slot = 0; Slot < Shown[Index]->GetNumMaterials(); ++Slot)
            {
                UMaterialInterface *Now = Shown[Index]->GetMaterial(Slot), *Was = Line.Own.IsValidIndex(Index) && Line.Own[Index].IsValidIndex(Slot) ? Line.Own[Index][Slot] : nullptr;
                Compare(Now, Was, Finish, Ours, Wrong);
                What.Add(FString::Printf(TEXT("%s[%d] %s -> %s"), *GetNameSafe(Shown[Index]->GetStaticMesh()), Slot, *GetNameSafe(Was), *GetNameSafe(Now)));
            }
        Check(Shown.Num() && Shown.Num() == Line.Own.Num() && Wrong == 0 && (Ours > 0) == (Finish != INDEX_NONE), FString::Printf(TEXT("trial %s %s: %d instances (were %d), %d of ours, %d wrong"), *Line.Name, When, Shown.Num(), Line.Own.Num(), Ours, Wrong));
        Check(Floats == Line.Floats, FString::Printf(TEXT("trial %s %s keeps its bend and colours"), *Line.Name, When));
        Covers(Shown, Finish, Line.Name + TEXT(" ") + When);
        if (Finish != INDEX_NONE)
            for (const FString &Each : What)
                UE_LOG(LogCladding, Display, TEXT("SELFTEST what %s: %s"), *Line.Name, *Each);
    }
    void TrialPaint()
    {
        for (FLine &Line : Lines)
        {
            for (const auto *Each : Drawn(Line.Building, &Line.Floats))
            {
                auto &Own = Line.Own.AddDefaulted_GetRef();
                for (int32 Slot = 0; Slot < Each->GetNumMaterials(); ++Slot)
                    Own.Add(Each->GetMaterial(Slot));
            }
            for (int32 Index = 0; Index < Line.Floats.Num(); ++Index)
                UE_LOG(LogCladding, Display, TEXT("SELFTEST data %s %d: %s"), *Line.Name, Index, *FString::JoinBy(Line.Floats[Index], TEXT(","), [](float Each) { return FString::SanitizeFloat(Each); }));
            Wear(Line.Building, Cladding::Loaded[0].Skin);
        }
        Later(&FCladdingSelfTest::TrialAgain);
    }
    /** As the build gun does on a click. */
    static void Wear(AFGBuildable *Building, UClass *Skin) { IFGColorInterface::Execute_SetCustomizationData(Building, Skinned(Skin)); IFGColorInterface::Execute_ApplyCustomizationData(Building, Ready(Building)); }
    static FFactoryCustomizationData Ready(AFGBuildable *Building)
    {
        FFactoryCustomizationData Data = Building->GetCustomizationData_Native();
        Data.Initialize(Building->GetWorld()->GetGameState<AFGGameState>());
        Data.NeedsSkinUpdate = true;
        return Data;
    }
    void TrialAgain()
    {
        for (FLine &Line : Lines)
        {
            TrialLook(Line, 0, TEXT("painted"));
            Wear(Line.Building, Cladding::Loaded[1].Skin);
        }
        Later(&FCladdingSelfTest::TrialClean);
    }
    void TrialClean()
    {
        for (FLine &Line : Lines)
        {
            TrialLook(Line, 1, TEXT("painted again"));
            Wear(Line.Building, Remover);
        }
        Later(&FCladdingSelfTest::TrialMany);
    }
    void TrialMany()
    {
        for (FLine &Line : Lines)
            TrialLook(Line, INDEX_NONE, TEXT("cleaned"));
        // What painting costs, on many of the same: each line is painted 200 times over, plain and in turn.
        for (FLine &Line : Lines)
        {
            double Took[2] = {};
            for (const int32 Ours : {0, 1})
            {
                const double Start = FPlatformTime::Seconds();
                for (int32 Turn = 0; Turn < 200; ++Turn)
                    Wear(Line.Building, Ours ? Cladding::Loaded[Turn % 2].Skin : Remover);
                Took[Ours] = (FPlatformTime::Seconds() - Start) * 1e6 / 200;
            }
            UE_LOG(LogCladding, Display, TEXT("SELFTEST cost %s: %.0f us without, %.0f us with a finish"), *Line.Name, Took[0], Took[1]);
        }
        for (FLine &Line : Lines) // for the save
            Wear(Line.Building, Cladding::Loaded[Turn(Line.Building->GetClass())].Skin);
        TrialOver();
    }
    // One built over another, as the build gun does it: the game gives the new one no paint of the old, neither its swatch nor its finish. It has to come
    // out clean and take a finish of its own.
    TArray<TPair<AFGBuildable *, FString>> Over;
    int32 Instances() const
    {
        int32 All = 0;
        for (TObjectIterator<ULightweightHierarchicalInstancedStaticMeshComponent> It; It; ++It)
            All += It->GetWorld() == World ? It->GetInstanceCount() : 0;
        return All;
    }
    void TrialOver()
    {
        UClass *Body = LoadClass<AFGCharacterPlayer>(nullptr, TEXT("/Game/FactoryGame/Character/Player/Char_Player.Char_Player_C"));
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto *By = World->SpawnActor<AFGCharacterPlayer>(Body, FVector(0, 50000, 63000), FRotator::ZeroRotator, Params);
        if (!By)
            return Check(false, TEXT("over: no player"));
        const TCHAR *const Steps[][2] = {{TEXT("ConveyorBeltMk1"), TEXT("ConveyorBeltMk2")}, {TEXT("ConveyorBeltMk5"), TEXT("ConveyorBeltMk6")}, {TEXT("ConveyorBeltMk6"), TEXT("ConveyorBeltMk1")}, {TEXT("ConveyorLiftMk1"), TEXT("ConveyorLiftMk6")}, {TEXT("Pipeline"), TEXT("PipelineMK2")},
                                         {TEXT("ConveyorBeltMk1"), TEXT("HyperbeltMk1")}, {TEXT("ConveyorLiftMk1"), TEXT("HyperliftMk1")}, {TEXT("Pipeline"), TEXT("HyperpipeMk1")}};
        UClass *Swatch = LoadClass<UFGFactoryCustomizationDescriptor_Swatch>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Swatches/SwatchDesc_Slot5.SwatchDesc_Slot5_C"));
        Check(Swatch != nullptr, TEXT("over: found a swatch"));
        double X = 0;
        for (const auto &[From, To] : Steps)
        {
            const FString Name = FString::Printf(TEXT("over: %s on %s"), To, From);
            AFGBuildable *Old = Lay(*Vanilla(From), FVector(X += 5000, 50000, 60000), false);
            FFactoryCustomizationData Data = Skinned(Cladding::Loaded[2].Skin);
            Data.SwatchDesc = Swatch;
            IFGColorInterface::Execute_SetCustomizationData(Old, Data);
            IFGColorInterface::Execute_ApplyCustomizationData(Old, Ready(Old));
            Check(Old->GetCustomizationData_Native().SwatchDesc == Swatch && Cladding::FinishOf(Old->GetCustomizationData_Native().SkinDesc) == 2, Name + TEXT(": the old one has a swatch and a finish"));
            const FString Mod = FString(To).StartsWith(TEXT("Hyperpipe")) ? TEXT("/Hyperpipes/") : FString(To).StartsWith(TEXT("Hyper")) ? TEXT("/Hyperbelt/") : TEXT("/Game/FactoryGame/Recipes/Buildings/");
            UClass *Recipe = LoadClass<UFGRecipe>(nullptr, *FString::Printf(TEXT("%sRecipe_%s.Recipe_%s_C"), *Mod, To, To), nullptr, LOAD_Quiet | LOAD_NoWarn);
            AFGHologram *H = Recipe ? AFGHologram::SpawnHologramFromRecipe(Recipe, By, Old->GetActorLocation(), By) : nullptr;
            if (!H)
            {
                Check(false, Name + TEXT(": no hologram"));
                continue;
            }
            H->TryUpgrade(FHitResult(Old, Old->FindComponentByClass<UPrimitiveComponent>(), Old->GetActorLocation(), FVector::UpVector));
            AFGBuildable *New = nullptr;
            if (H->GetUpgradedActor() == Old)
            {
                IFGDismantleInterface::Execute_PreUpgrade(Old);
                TArray<AActor *> Children;
                New = Cast<AFGBuildable>(H->Construct(Children, FNetConstructionID()));
                if (New)
                {
                    IFGDismantleInterface::Execute_Upgrade(Old, New);
                    IFGDismantleInterface::Execute_Dismantle(Old);
                }
            }
            Check(New != nullptr, Name + TEXT(" is built"));
            H->Destroy();
            if (New)
                Over.Emplace(New, Name);
        }
        By->Destroy();
        Later(&FCladdingSelfTest::TrialGone);
    }
    void TrialGone()
    {
        for (const auto &[Building, Name] : Over)
        {
            const FFactoryCustomizationData &Data = Building->GetCustomizationData_Native();
            int32 Ours = 0;
            for (const auto *Each : Drawn(Building))
                Ours += Each->GetMaterials().ContainsByPredicate([](const UMaterialInterface *One) { return Cladding::Ours.Contains(One); });
            Check(!Ours && Cladding::FinishOf(Data.SkinDesc) == INDEX_NONE, Name + TEXT(" comes out without a finish, and the game gives it the swatch ") + GetNameSafe(Data.SwatchDesc));
            Wear(Building, Cladding::Loaded[3].Skin);
            // Until it has been put together it is out of sight, and the painter waits; a server never gets to the end of that by itself.
            Building->ProcessEvent(Building->FindFunctionChecked(TEXT("OnBuildEffectFinished")), nullptr);
        }
        Later(&FCladdingSelfTest::TrialTaken);
    }
    void TrialTaken()
    {
        for (const auto &[Building, Name] : Over)
        {
            Covers(Drawn(Building), 3, Name);
            IFGDismantleInterface::Execute_Dismantle(Building);
        }
        Later(&FCladdingSelfTest::TrialCrowd);
    }
    // Thousands at once: what the paint calls take, and then the painter, which does the lifts, until every one shows its finish.
    void TrialCrowd()
    {
        const int32 Before = Instances();
        TArray<AFGBuildable *> Belts, Lifts;
        for (int32 Index = 0; Index < 4000; ++Index)
            (Index < 3000 ? Belts : Lifts).Add(Lay(*Vanilla(Index < 3000 ? TEXT("ConveyorBeltMk1") : TEXT("ConveyorLiftMk1")), FVector(1500 * (Index % 64), 60000 + 1500 * (Index / 64), 60000), false));
        auto *Painter = World->GetSubsystem<UCladdingPainter>();
        const auto Wrong = [](const TArray<AFGBuildable *> &All, int32 Finish) {
            return Algo::CountIf(All, [Finish](const AFGBuildable *Each) {
                const auto Shown = Drawn(Each);
                return Shown.IsEmpty() || !Algo::AllOf(Shown, [Finish](const auto *One) { return Cladding::Ours.Contains(One->GetMaterial(0)) == (Finish != INDEX_NONE) && (Finish == INDEX_NONE || One->GetMaterial(0)->GetName().StartsWith(Cladding::Finishes[Finish])); });
            });
        };
        for (const int32 Finish : {0, 1, int32(INDEX_NONE)})
        {
            const TCHAR *What = Finish == INDEX_NONE ? TEXT("cleaned") : Finish ? TEXT("painted again") : TEXT("painted");
            double Took[2] = {};
            for (const int32 Which : {0, 1})
            {
                const double Start = FPlatformTime::Seconds();
                for (AFGBuildable *Each : Which ? Lifts : Belts)
                    Wear(Each, Finish == INDEX_NONE ? Remover : Cladding::Loaded[Finish].Skin);
                Took[Which] = (FPlatformTime::Seconds() - Start) * 1000;
            }
            int32 Frames = 0;
            double Total = 0, Worst = 0;
            for (; Frames < 2000 && (Frames % 5 || Wrong(Lifts, Finish)); ++Frames)
            {
                const double Start = FPlatformTime::Seconds();
                Painter->Tick(0);
                const double One = (FPlatformTime::Seconds() - Start) * 1000;
                Total += One;
                Worst = FMath::Max(Worst, One);
            }
            UE_LOG(LogCladding, Display, TEXT("SELFTEST crowd %s: %d belts %.0f ms, %d lifts %.0f ms, then the painter %d frames, %.0f ms in all, %.1f ms at most"), What, Belts.Num(), Took[0], Lifts.Num(), Took[1], Frames, Total, Worst);
            Check(!Wrong(Belts, Finish) && !Wrong(Lifts, Finish), FString::Printf(TEXT("crowd %s: %d belts and %d lifts wrong"), What, Wrong(Belts, Finish), Wrong(Lifts, Finish)));
        }
        double Idle = FPlatformTime::Seconds();
        for (int32 Frame = 0; Frame < 100; ++Frame)
            Painter->Tick(0);
        UE_LOG(LogCladding, Display, TEXT("SELFTEST crowd: the painter with nothing to do takes %.2f ms a frame"), (FPlatformTime::Seconds() - Idle) * 10);
        for (const auto *All : {&Belts, &Lifts})
            for (AFGBuildable *Each : *All)
            {
                Wear(Each, Cladding::Loaded[0].Skin);
                if (All == &Belts || Lifts.Find(Each) % 2) // half the lifts go before the painter has been round
                    IFGDismantleInterface::Execute_Dismantle(Each);
            }
        for (int32 Frame = 0; Frame < 200; ++Frame)
            Painter->Tick(0);
        for (int32 Index = 0; Index < Lifts.Num(); Index += 2)
            IFGDismantleInterface::Execute_Dismantle(Lifts[Index]);
        Emptied = Before;
        Later(&FCladdingSelfTest::TrialEmpty); // a building goes when its dismantling has been shown
    }
    int32 Emptied = 0;
    void TrialEmpty()
    {
        Check(Instances() == Emptied, FString::Printf(TEXT("crowd: %d instances left behind"), Instances() - Emptied));
        Done();
    }
    void Done() { UE_LOG(LogCladding, Display, TEXT("SELFTEST done: %d passed, %d failed"), Passes, Failures); }
};
