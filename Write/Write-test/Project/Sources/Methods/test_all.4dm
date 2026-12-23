//%attributes = {"invisible":true}
// tools/run_4d_tests.py runs everything. With --dataless, the tests that need records are skipped.
If (Application info.headless)
	var $one : Text
	var $value : Real
	ON ERR CALL("test_on_4d_error"; ek global)
	$value:=Get database parameter(User param value; $one)
	If ($one="test_@")
		test_step($one)
		LOG EVENT(Into system standard outputs; "PASS\n"; Information message)
		return 
	End if 
	test_step("test_text")
	test_step("test_styles")
	test_step("test_references")
	test_step("test_events")
	test_step("test_files")
	test_step("test_commands")
	test_step("test_component")
	test_step("test_samples")
	If (Data file#"")
		test_step("test_records")
	Else   // --dataless, as in the Build and Test workflow: 4D cannot save a record
		LOG EVENT(Into system standard outputs; "skip test_records: no data file\n"; Information message)
	End if 
	LOG EVENT(Into system standard outputs; "PASS\n"; Information message)
End if 
