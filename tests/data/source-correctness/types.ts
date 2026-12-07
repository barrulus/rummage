interface Value { text: string; }
// comment
const identity = <T>(x: T): T => x;
const result = identity<string>("/*");
if (result) /[/*]/.test(result);
// comment
