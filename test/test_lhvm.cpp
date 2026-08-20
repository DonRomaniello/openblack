/*******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#include <cstdlib>

#include <string>
#include <utility>
#include <vector>

#include <LHVM.h>
#include <LHVMFile.h>
#include <gtest/gtest.h>

using namespace openblack::lhvm;

namespace
{

VMInstruction PushF(float value)
{
	return {Opcode::Push, VMMode::Immediate, DataType::Float, VMValue(value), 0};
}

VMInstruction PushRef(uint32_t varId)
{
	return {Opcode::Push, VMMode::Reference, DataType::Float, VMValue(varId), 0};
}

VMInstruction PopRef(uint32_t varId)
{
	return {Opcode::Pop, VMMode::Reference, DataType::Float, VMValue(varId), 0};
}

VMInstruction PopDiscard()
{
	return {Opcode::Pop, VMMode::Immediate, DataType::Float, VMValue(0.0f), 0};
}

VMInstruction AddF()
{
	return {Opcode::Add, VMMode::Immediate, DataType::Float, VMValue(0.0f), 0};
}

VMInstruction Sys(int32_t functionId)
{
	return {Opcode::Sys, VMMode::Immediate, DataType::Int, VMValue(functionId), 0};
}

VMInstruction EndScript()
{
	return {Opcode::End, VMMode::Immediate, DataType::Float, VMValue(0.0f), 0};
}

VMInstruction RunScript(uint32_t scriptId, bool async)
{
	return {Opcode::Run, async ? VMMode::Async : VMMode::Sync, DataType::Int, VMValue(scriptId), 0};
}

VMInstruction JmpBackward(uint32_t address)
{
	return {Opcode::Jmp, VMMode::Backward, DataType::Int, VMValue(address), 0};
}

VMInstruction Except(uint32_t handlerAddress)
{
	return {Opcode::Except, VMMode::Immediate, DataType::Int, VMValue(handlerAddress), 0};
}

VMInstruction RetExcept()
{
	return {Opcode::RetExcept, VMMode::Immediate, DataType::Float, VMValue(0.0f), 0};
}

VMInstruction NoOpLine()
{
	return {Opcode::Line, VMMode::Immediate, DataType::Float, VMValue(0.0f), 0};
}

VMScript MakeScript(std::string name, uint32_t instructionAddress, uint32_t scriptId, uint32_t globalCount)
{
	return {std::move(name), "test.txt", ScriptType::Script, globalCount, {}, instructionAddress, 0, scriptId};
}

class TestLhvm: public ::testing::Test
{
protected:
	void SetUp() override
	{
		// id 0 is never called (NONE)
		_functions.emplace_back(nullptr, 0, 0, "NONE");
		// id 1: well-behaved native honoring its declared signature
		_functions.emplace_back(
		    [this] {
			    const auto b = _vm.Popf();
			    const auto a = _vm.Popf();
			    _vm.Pushf(a + b);
		    },
		    2, 1, "ADD2");
		// id 2: stub which neither pops its arguments nor pushes its result
		_functions.emplace_back([] {}, 2, 1, "STUB_NO_POP");
		// id 3: stub which pushes its result without popping its arguments
		_functions.emplace_back([this] { _vm.Pushf(42.0f); }, 2, 1, "STUB_PUSH_ONLY");
		// id 4: no implementation provided at all
		_functions.emplace_back(nullptr, 2, 1, "NULL_IMPL");

		_vm.Initialise(
		    &_functions, nullptr, nullptr, nullptr,
		    [this](ErrorCode code, const std::string v0, uint32_t /*v1*/) { _errors.emplace_back(code, v0); }, nullptr,
		    nullptr);
	}

	void Load(const std::vector<VMInstruction>& instructions, const std::vector<VMScript>& scripts,
	          const std::vector<std::string>& globals)
	{
		const LHVMFile file(LHVMVersion::BlackAndWhite, globals, instructions, {}, scripts, {});
		ASSERT_EQ(_vm.LoadBinary(file), EXIT_SUCCESS);
	}

	[[nodiscard]] float GlobalValue(uint32_t varId) const { return _vm.GetVariables().at(varId).value.floatVal; }

	LHVM _vm;
	std::vector<NativeFunction> _functions;
	std::vector<std::pair<ErrorCode, std::string>> _errors;
};

TEST_F(TestLhvm, pushAddPopRunsToCompletion)
{
	Load(
	    {
	        PushF(2.0f),
	        PushF(3.0f),
	        AddF(),
	        PopRef(1),
	        EndScript(),
	    },
	    {MakeScript("main", 0, 1, 1)}, {"result"});
	ASSERT_NE(_vm.StartScript("main", ScriptType::All), 0u);
	_vm.LookIn(ScriptType::All);
	EXPECT_FLOAT_EQ(GlobalValue(1), 5.0f);
	EXPECT_TRUE(_vm.GetTasks().empty());
	EXPECT_TRUE(_errors.empty());
}

TEST_F(TestLhvm, nativeCallHonoringSignature)
{
	Load(
	    {
	        PushF(2.0f),
	        PushF(3.0f),
	        Sys(1),
	        PopRef(1),
	        EndScript(),
	    },
	    {MakeScript("main", 0, 1, 1)}, {"result"});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	EXPECT_FLOAT_EQ(GlobalValue(1), 5.0f);
	EXPECT_TRUE(_vm.GetTasks().empty());
	EXPECT_TRUE(_errors.empty());
}

TEST_F(TestLhvm, nativeStubWithoutPopsIsRebalanced)
{
	// Each iteration would leak 2 arguments if the VM did not rebalance the
	// stack against the declared signature; 40 iterations would overflow the
	// 32-slot task stack.
	std::vector<VMInstruction> instructions;
	for (int i = 0; i < 40; i++)
	{
		instructions.emplace_back(PushF(1.0f));
		instructions.emplace_back(PushF(2.0f));
		instructions.emplace_back(Sys(2));
		instructions.emplace_back(PopDiscard());
	}
	instructions.emplace_back(PushF(7.0f));
	instructions.emplace_back(PopRef(1));
	instructions.emplace_back(EndScript());
	Load(instructions, {MakeScript("main", 0, 1, 1)}, {"result"});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	EXPECT_FLOAT_EQ(GlobalValue(1), 7.0f);
	EXPECT_TRUE(_vm.GetTasks().empty());
	EXPECT_TRUE(_errors.empty());
}

TEST_F(TestLhvm, nativeStubPushingWithoutPopsIsRebalanced)
{
	std::vector<VMInstruction> instructions;
	for (int i = 0; i < 40; i++)
	{
		instructions.emplace_back(PushF(1.0f));
		instructions.emplace_back(PushF(2.0f));
		instructions.emplace_back(Sys(3));
		instructions.emplace_back(PopDiscard());
	}
	instructions.emplace_back(PushF(7.0f));
	instructions.emplace_back(PopRef(1));
	instructions.emplace_back(EndScript());
	Load(instructions, {MakeScript("main", 0, 1, 1)}, {"result"});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	EXPECT_FLOAT_EQ(GlobalValue(1), 7.0f);
	EXPECT_TRUE(_vm.GetTasks().empty());
	EXPECT_TRUE(_errors.empty());
}

TEST_F(TestLhvm, nativeWithoutImplementationAdjustsStack)
{
	Load(
	    {
	        PushF(1.0f),
	        PushF(2.0f),
	        Sys(4),
	        PopRef(1),
	        EndScript(),
	    },
	    {MakeScript("main", 0, 1, 1)}, {"result"});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	EXPECT_FLOAT_EQ(GlobalValue(1), 0.0f);
	EXPECT_TRUE(_vm.GetTasks().empty());
	EXPECT_TRUE(_errors.empty());
}

TEST_F(TestLhvm, unknownNativeIsReported)
{
	Load(
	    {
	        Sys(99),
	        EndScript(),
	    },
	    {MakeScript("main", 0, 1, 0)}, {});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	ASSERT_EQ(_errors.size(), 1u);
	EXPECT_EQ(_errors[0].first, ErrorCode::ErrNativeFuncNotFound);
}

TEST_F(TestLhvm, popOnEmptyStackIsReported)
{
	Load(
	    {
	        PopDiscard(),
	        EndScript(),
	    },
	    {MakeScript("main", 0, 1, 0)}, {});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	ASSERT_EQ(_errors.size(), 1u);
	EXPECT_EQ(_errors[0].first, ErrorCode::ErrStackEmpty);
}

TEST_F(TestLhvm, syncRunBlocksCallerUntilChildEnds)
{
	Load(
	    {
	        // main
	        RunScript(2, false),
	        PushF(1.0f),
	        PopRef(2),
	        EndScript(),
	        // child
	        PushF(1.0f),
	        PopRef(1),
	        EndScript(),
	    },
	    {MakeScript("main", 0, 1, 2), MakeScript("child", 4, 2, 2)}, {"childRan", "mainDone"});
	_vm.StartScript("main", ScriptType::All);
	_vm.LookIn(ScriptType::All);
	// main must not have progressed past the sync call on the first turn
	EXPECT_FLOAT_EQ(GlobalValue(2), 0.0f);
	_vm.LookIn(ScriptType::All);
	_vm.LookIn(ScriptType::All);
	EXPECT_FLOAT_EQ(GlobalValue(1), 1.0f);
	EXPECT_FLOAT_EQ(GlobalValue(2), 1.0f);
	EXPECT_TRUE(_vm.GetTasks().empty());
	EXPECT_TRUE(_errors.empty());
}

TEST_F(TestLhvm, exceptionHandlerRunsEveryTurn)
{
	Load(
	    {
	        // main body: register handler, then yield forever
	        Except(3),
	        NoOpLine(),
	        JmpBackward(1),
	        // handler: count += 1
	        PushRef(1),
	        PushF(1.0f),
	        AddF(),
	        PopRef(1),
	        RetExcept(),
	    },
	    {MakeScript("main", 0, 1, 1)}, {"count"});
	_vm.StartScript("main", ScriptType::All);
	// The first turn registers the handler; it runs on each subsequent turn.
	for (int i = 0; i < 5; i++)
	{
		_vm.LookIn(ScriptType::All);
	}
	EXPECT_FLOAT_EQ(GlobalValue(1), 4.0f);
	EXPECT_EQ(_vm.GetTasks().size(), 1u);
	EXPECT_TRUE(_errors.empty());
	_vm.StopAllTasks();
}

} // namespace
