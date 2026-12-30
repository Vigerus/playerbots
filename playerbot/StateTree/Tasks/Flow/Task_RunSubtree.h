#pragma once

#include "playerbot/StateTree/STAI_TaskFactory.h"

namespace ai
{
    class STAI_TreeInstance;

    // runtime context of Task_RunSubtree: the bot running the subtree
    struct Task_RunSubtreeContext : public STAI_TaskContext
    {
        Task_RunSubtreeContext();
        virtual ~Task_RunSubtreeContext();

        std::unique_ptr<STAI_TreeInstance> subtree;   // nullptr when the subtree is not loaded
        bool created = false;                         // the bot's subtree was created (on the first OnEnterState)
    };

    // Runs another STAI tree file as the task of this node.
    //   <Task class="Task_RunSubtree">
    //     <Subtree filename="statetree/STAI_NonCombat.xml"/>
    //   </Task>
    // A tree with <Parameters> gets their values (a tree with parameter values is loaded once per value set):
    //     <Subtree filename="statetree/STAI_NonCombat_Questing.xml">
    //       <Param name="Class" value="Warrior"/>
    //     </Subtree>
    // The subtree is the shared tree of the library (every STAI_*.xml of the statetree directory is preloaded), linked
    // into the task at server start: entering the task loads and looks up nothing. A tree whose subtree is missing,
    // fails to load or runs the tree itself again is not loaded.
    // The bot's instance of the subtree (its contexts) is created on the first OnEnterState. Runs have no History entries of their own,
    // the subtree's tasks log theirs.
    // The subtree is pushed on the tree stack: OnEnterState starts it, OnTick ticks it (Running) until it finished
    // (Succeeded through a STAI_FinishTreeTask state or a transition to Succeeded, Failed through a transition to
    // Failed; the subtree is popped); while it runs, the tree of this state only ticks its active states.
    // OnExitState finishes the subtree when it still runs (the bot left the state). Failed when the subtree is not
    // loaded. (RedStateTree's linked asset state / Run Parallel StateTree.)
    class Task_RunSubtree : public STAI_TaskBase
    {
    public:
        explicit Task_RunSubtree(const std::string& file);

        static void Validate(const STAI_TaskConfig& config);
        static std::unique_ptr<STAI_TaskBase> Create(const STAI_TaskConfig& config);

        virtual const char* GetNodeClass() const override { return "Task_RunSubtree"; }
        inline static std::string task_name = "RunSubtree";
        virtual std::string GetName() const override { return task_name; }

        virtual const STAI_TaskContextType& GetContextType() const override;

        virtual EActionRunStatus OnEnterState(STAI_TaskContext& context) const override;
        virtual EActionRunStatus OnTick(STAI_TaskContext& context, uint32 elapsed, bool minimal) const override;
        virtual void OnExitState(STAI_TaskContext& context) const override;
        virtual bool ShouldCallTick() const override { return true; }

        virtual bool HoldsActiveTree(const STAI_TaskContext& context) const override;
        virtual std::vector<std::string> GetReferencedTrees() const override { return { file }; }
        virtual void LinkReferencedTrees(const std::function<std::shared_ptr<const STAI_TreeAsset>(const std::string& file)>& find) override;
        virtual const STAI_TreeAsset* GetLinkedTree() const override { return tree.get(); }

        virtual std::string GetDebugInfo() const override { return "Run " + file; }
        virtual void AppendDebugTreeStack(const STAI_TaskContext& context, std::vector<StateNodeDebugTree>& stack) const override;
        virtual STAI_TreeInstance* GetRunningSubtree(STAI_TaskContext& context) const override;

    private:
        std::string file;                               // relative to the config directory, with ?<param>=<value>&... (STAI_TreeAsset::MakeReference)
        std::shared_ptr<const STAI_TreeAsset> tree;     // the loaded file, linked at server start
    };
}
