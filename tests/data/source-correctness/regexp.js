if (true) /[/*]/.test("x");
// actual comment
const value = 1;
if (
true
) /[/*]/.test("x");
// actual comment
const obj = {if() {return 2;}};
obj.if() / 2;
// actual comment
if (true) {} /[/*]/.test("x");
const quotient = {} / 2;
const fn = function() {} / 2;
// actual comment
function f() {} /[/*]/.test("x");
const arrow = (() => {}) / 2;
// actual comment
const shifted = (1<<4) + (16>>2) + (16>>>2);
// actual comment
