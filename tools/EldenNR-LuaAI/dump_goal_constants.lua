-- Evaluate a goal-list in an empty proxy environment. No engine or IO APIs are
-- visible to the input chunk. Every assignment must be an integer GOAL_* value.
local values = {}
local writes = 0
local function assign(env, name, value)
    assert(type(name) == "string" and string.find(name, "^GOAL_[A-Za-z0-9_]+$"), "Non-goal binding")
    assert(type(value) == "number" and value == math.floor(value), "Non-integer goal binding: " .. name)
    assert(values[name] == nil or values[name] == value, "Conflicting duplicate goal binding: " .. name)
    values[name] = value
    writes = writes + 1
end
local env = setmetatable({}, {__index = values, __newindex = assign})
local chunk = assert(loadfile(arg[1]))
setfenv(chunk, env)
chunk()
local names = {}
for name in pairs(values) do table.insert(names, name) end
table.sort(names)
assert(table.getn(names) > 0, "Empty goal list")
for _, name in ipairs(names) do io.write(name, "\t", string.format("%.0f", values[name]), "\n") end
