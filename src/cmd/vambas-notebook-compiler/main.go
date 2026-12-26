// vambas-notebook-compiler provides the Go frontend to a single native worker.
package main

/*
#include <stddef.h>
*/
import "C"

import (
	"context"
	"encoding/json"

	"sihlfall.ch/vambas-vai/internal/notebook"
)

var session notebook.Session

//export vambas_notebook_prepare
func vambas_notebook_prepare(code *C.char, length C.size_t, triple *C.char) *C.char {
	result := session.Prepare(C.GoStringN(code, C.int(length)), C.GoString(triple))
	data, _ := json.Marshal(result) // Compilation contains only JSON primitives.
	return C.CString(string(data))
}

//export vambas_notebook_accept
func vambas_notebook_accept() {
	session.Accept()
}

//export vambas_notebook_semantic_tokens
func vambas_notebook_semantic_tokens(code *C.char, length C.size_t) *C.char {
	result, err := session.SemanticTokens(context.Background(), C.GoStringN(code, C.int(length)))
	var data []byte
	if err != nil {
		data, _ = json.Marshal(map[string]string{"error": err.Error()})
	} else {
		data, _ = json.Marshal(result)
	}
	return C.CString(string(data))
}

func main() {}
