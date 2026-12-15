local M = { name = "hello_lua" }
function M.sum(list)
	local total = 0
	for i = 0, list:size() - 1 do total = total + list:get(i):asInt() end
	return total
end
return M
