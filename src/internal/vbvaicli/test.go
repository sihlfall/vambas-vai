package vbvaicli

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"strings"

	"sihlfall.ch/vambas-vai/internal/nativebuild"
	"sihlfall.ch/vambas-vai/project"
	"sihlfall.ch/vambas-vai/testdiscovery"
	"sihlfall.ch/vambas-vai/testrunner"
)

type testEvent struct {
	Action  string
	Package string
	Test    string             `json:",omitempty"`
	Elapsed float64            `json:",omitempty"`
	Output  string             `json:",omitempty"`
	Issues  []testrunner.Issue `json:",omitempty"`
}

func test(ctx context.Context, o *options, stdout, stderr io.Writer) (int, error) {
	o.warnUnused(stderr, "o", "o:ir", "o:semantic-ir", "entry", "buildmode", "com-events")
	if o.list {
		o.warnUnused(stderr, nativeOptions...)
	}
	load := o.loadOptions()
	triple := ""
	if o.target != "" {
		target, err := nativebuild.ResolveTarget(o.target, 0)
		if err != nil {
			return 2, err
		}
		triple, load.TargetPointerBits = target.Triple, target.PointerBits
	}
	config, err := project.LoadConfigWithOptions(ctx, load)
	if err != nil {
		return 2, err
	}
	for _, output := range []string{o.jsonReport, o.junit} {
		if output == "-" {
			return 2, fmt.Errorf("report output requires a file; use -json for stdout")
		}
	}
	if err := validateOutputs(config, o, o.jsonReport, o.junit); err != nil {
		return 2, err
	}
	p, err := project.NewSession(config).Snapshot().Program(ctx)
	if err != nil {
		return 2, err
	}
	manifest, ds := (testdiscovery.Rubberduck{}).Discover(p)
	if len(ds) != 0 {
		for _, diagnostic := range ds {
			fmt.Fprintln(stderr, testrunner.Diagnostic(diagnostic))
		}
		return 2, fmt.Errorf("test discovery failed with %d diagnostic(s)", len(ds))
	}
	settings := testrunner.Options{
		Clang: o.clang, RuntimeDir: o.runtimeDir, Optimization: o.optimization, TargetTriple: triple,
		Strip:         o.strip,
		Compatibility: *o.compatibility, UncheckedFloating: o.uncheckedFloating, NoDebugPrint: o.noDebugPrint,
		RunPattern: o.runPattern, Category: o.category, TestIDs: o.testIDs, Lifecycle: o.lifecycle, Timeout: o.timeout,
		WorkDir: o.workdir, KeepWork: o.work, WorkOutput: stderr, BackendArgs: o.backendArgs, LinkerArgs: o.linkerArgs,
	}
	encoder := json.NewEncoder(stdout)
	if o.list {
		for _, suite := range manifest.Suites {
			for _, candidate := range suite.Tests {
				match, err := testrunner.Match(candidate, settings)
				if err != nil {
					return 2, err
				}
				if !match {
					continue
				}
				if o.json {
					if err := encoder.Encode(testEvent{Action: "list", Package: config.Name, Test: candidate.Name}); err != nil {
						return 1, err
					}
				} else {
					fmt.Fprintln(stdout, candidate.ID)
				}
			}
		}
		return 0, nil
	}
	if o.json {
		if err := encoder.Encode(testEvent{Action: "start", Package: config.Name}); err != nil {
			return 1, err
		}
	}
	settings.OnResult = func(result testrunner.Result) error {
		if o.json {
			action := "fail"
			if result.Status == "passed" {
				action = "pass"
			} else if result.Status == "skipped" {
				action = "skip"
			}
			return encoder.Encode(testEvent{Action: action, Package: config.Name, Test: result.Test.Name,
				Elapsed: result.Duration.Seconds(), Issues: result.Issues})
		}
		fmt.Fprintf(stdout, "%s %s (%d assertions)\n", result.Status, result.Test.Name, result.Assertions)
		for _, issue := range result.Issues {
			fmt.Fprintf(stdout, "  [%s] %s: %s\n", issue.Phase, issue.Method, issue.Message)
		}
		return nil
	}
	report, err := testrunner.Run(ctx, p, manifest, settings)
	if err != nil {
		if o.json {
			encoder.Encode(testEvent{Action: "fail", Package: config.Name, Output: err.Error()})
		}
		return 2, err
	}
	if o.jsonReport != "" {
		data, err := json.MarshalIndent(report, "", "  ")
		if err != nil {
			return 1, err
		}
		if err := writeText(o.jsonReport, string(data)+"\n", stdout); err != nil {
			return 1, err
		}
	}
	if o.junit != "" {
		data, err := report.JUnit()
		if err != nil {
			return 1, err
		}
		if err := writeText(o.junit, string(data), stdout); err != nil {
			return 1, err
		}
	}
	for _, diagnostic := range report.CompileDiagnostics {
		fmt.Fprintln(stderr, diagnostic)
	}
	for _, suite := range report.Suites {
		for _, issue := range suite.Issues {
			if o.json {
				if err := encoder.Encode(testEvent{Action: "output", Package: config.Name, Output: issue.Message, Issues: []testrunner.Issue{issue}}); err != nil {
					return 1, err
				}
			} else {
				fmt.Fprintf(stdout, "%s [%s]: %s\n", suite.Name, issue.Phase, issue.Message)
			}
		}
	}
	action := "pass"
	if report.Failed() {
		action = "fail"
	}
	if o.json {
		if err := encoder.Encode(testEvent{Action: action, Package: config.Name, Output: strings.Join(report.CompileDiagnostics, "\n")}); err != nil {
			return 1, err
		}
	} else {
		total, passed, skipped := 0, 0, 0
		for _, suite := range report.Suites {
			for _, result := range suite.Tests {
				total++
				if result.Status == "passed" {
					passed++
				}
				if result.Status == "skipped" {
					skipped++
				}
			}
		}
		fmt.Fprintf(stdout, "%d tests: %d passed, %d skipped, %d other outcomes\n", total, passed, skipped, total-passed-skipped)
	}
	if len(report.CompileDiagnostics) != 0 {
		return 2, nil
	}
	if report.Failed() {
		return 1, nil
	}
	return 0, nil
}
